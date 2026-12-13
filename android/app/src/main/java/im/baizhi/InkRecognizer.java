package im.baizhi;

import java.io.DataInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.Arrays;
import java.util.List;
import java.util.zip.CRC32;

/**
 * Offline single-character handwriting search. See android/ink/prepare.js for
 * the corresponding sampler and compact, stroke-count-sorted BZI1 format.
 */
public final class InkRecognizer {
    private static final int MAX_STROKES = 40;
    private static final int FEATURES = 3 * 3 * 4;
    private static final int HEADER = 4 + FEATURES;
    private static final int STEP = 5 * 2;
    private static final int SHORTLIST = 128;
    private static final String[] EMPTY = new String[0];
    private final byte[] data;
    // The first byte offset for each stroke count, including a final sentinel.
    private final int[] first = new int[MAX_STROKES + 2];

    /** Reads the templates once. The caller owns the stream. */
    public InkRecognizer(InputStream in) throws IOException {
        DataInputStream stream = new DataInputStream(in);
        if (stream.readInt() != 0x425a4931) throw new IOException("Invalid BZI1 signature");
        int noticeLength = stream.readUnsignedShort();
        int count = stream.readUnsignedShort();
        int size = stream.readInt();
        int checksum = stream.readInt();
        if (count == 0 || size < count * (HEADER + STEP) || size > 4 * 1024 * 1024)
            throw new IOException("Invalid BZI1 size");
        stream.readFully(new byte[noticeLength]);
        data = new byte[size];
        stream.readFully(data);
        CRC32 crc = new CRC32();
        crc.update(data);
        if ((int) crc.getValue() != checksum) throw new IOException("Corrupt BZI1 templates");

        int offset = 0, last = 0;
        boolean[] seen = new boolean[65536];
        for (int i = 0; i < count; i++) {
            if (offset > size - HEADER) throw new IOException("Truncated BZI1 record");
            int n = data[offset + 3];
            char ch = character(offset);
            if (n <= 0 || n > MAX_STROKES || n < last || seen[ch] || Character.isSurrogate(ch))
                throw new IOException("Invalid BZI1 record");
            seen[ch] = true;
            while (last < n) first[++last] = offset;
            offset += HEADER + n * STEP;
        }
        if (offset != size) throw new IOException("Invalid BZI1 payload length");
        while (last <= MAX_STROKES) first[++last] = size;
    }

    private char character(int p) {
        return (char) ((data[p] & 255) << 8 | (data[p + 1] & 255));
    }

    /**
     * Each stroke is x,y pairs in screen coordinates (positive y goes down).
     * Search is read-only, has no dependency on the Android UI, and can run
     * on a worker. A single tap is intentionally ignored.
     */
    public String[] recognize(List<float[]> strokes, int limit) {
        if (limit <= 0 || strokes == null || strokes.isEmpty() || strokes.size() > MAX_STROKES)
            return EMPTY;
        int[] points = sample(strokes);
        if (points == null) return EMPTY;
        int n = points.length / STEP;
        int[] features = histogram(points);

        // Compare direction and position before doing expensive stroke matching.
        // A count window lets writers split corners and occasionally join strokes.
        Ranking coarse = new Ranking(SHORTLIST);
        for (int m = Math.max(1, n - 2 - n / 4); m <= Math.min(MAX_STROKES, n + 2 + n / 3); m++) {
            int gap = Math.abs(n - m);
            int penalty = 3900 * gap / (3 + n / 3);
            for (int p = first[m]; p < first[m + 1]; p += HEADER + STEP * m) {
                int distance = penalty + (data[p + 2] == 0 ? 400 : 0);
                for (int k = 0; k < FEATURES; k++) {
                    int d = features[k] - data[p + 4 + k];
                    distance += d * d;
                }
                coarse.offer(p, distance);
            }
        }

        Ranking fine = new Ranking(Math.min(32, limit));
        int[] minima = new int[MAX_STROKES];
        for (int i = 0; i < coarse.size; i++) {
            int p = coarse.indices[i], m = data[p + 3];
            int geometry = strokeDistance(points, n, p + HEADER, m, minima);
            int countPenalty = 22000 * Math.abs(n - m) / (3 + n);
            // A short, box-like figure is generally 口 rather than the radical 囗.
            // Reduce this frequency bias when a rarer shape matches closely or
            // has enough detail to distinguish it on its own.
            int rarePenalty = data[p + 2] == 0 ?
                Math.min(7200, geometry * 12 / (n * n - n + 1)) : 0;
            fine.offer(p, geometry + countPenalty + rarePenalty + coarse.scores[i] / 2);
        }
        String[] result = new String[fine.size];
        for (int i = 0; i < fine.size; i++) result[i] = String.valueOf(character(fine.indices[i]));
        return result;
    }

    /** Bidirectional nearest strokes allow reordered and backwards pen paths. */
    private int strokeDistance(int[] points, int n, int offset, int m, int[] minima) {
        Arrays.fill(minima, 0, m, Integer.MAX_VALUE);
        int sum = 0;
        for (int i = 0; i < n; i++) {
            int best = Integer.MAX_VALUE;
            for (int j = 0; j < m; j++) {
                int p = offset + STEP * j;
                int forward = 0, reverse = 1800;
                for (int k = 0; k < STEP; k += 2) {
                    int x = points[STEP * i + k], y = points[STEP * i + k + 1];
                    int dx = x - (data[p + k] & 255), dy = y - (data[p + k + 1] & 255);
                    forward += dx * dx + dy * dy;
                    dx = x - (data[p + STEP - 2 - k] & 255);
                    dy = y - (data[p + STEP - 1 - k] & 255);
                    reverse += dx * dx + dy * dy;
                }
                int distance = Math.min(forward, reverse) + Math.min(2400, Math.abs(i - j) * 800);
                best = Math.min(best, distance);
                minima[j] = Math.min(minima[j], distance);
            }
            sum += best;
        }
        for (int j = 0; j < m; j++) sum += minima[j];
        return sum / (n + m);
    }

    // Normalize the whole character, then interpolate five equally spaced points
    // per path by arc length. A zero-length stroke inside a character is a dot.
    private static int[] sample(List<float[]> strokes) {
        double left = Double.POSITIVE_INFINITY, right = Double.NEGATIVE_INFINITY;
        double top = left, bottom = right;
        int longest = 0;
        for (float[] line : strokes) {
            if (line == null || line.length < 2 || (line.length & 1) != 0 || line.length > 16384)
                return null;
            longest = Math.max(longest, line.length);
            for (int i = 0; i < line.length; i += 2) {
                double x = line[i], y = line[i + 1];
                left = Math.min(left, x);
                right = Math.max(right, x);
                top = Math.min(top, y);
                bottom = Math.max(bottom, y);
            }
        }
        double w = right - left, h = bottom - top, size = Math.max(w, h);
        if (!(size > 0 && size < Double.POSITIVE_INFINITY)) return null;
        double sx = 255 / (.65 * w + .35 * size), sy = 255 / (.65 * h + .35 * size);
        double cx = (left + right) / 2, cy = (top + bottom) / 2;
        int[] points = new int[STEP * strokes.size()];
        double[] lengths = new double[longest];
        int out = 0;
        for (int index = 0; index < strokes.size(); index++) {
            float[] line = strokes.get(index);
            if (index + 1 < strokes.size() && splitCorner(line, strokes.get(index + 1), size)) {
                float[] next = strokes.get(++index);
                line = Arrays.copyOf(line, line.length + next.length);
                System.arraycopy(next, 0, line, line.length - next.length, next.length);
            }
            int last = line.length / 2 - 1;
            for (int i = 1; i <= last; i++) {
                double dx = ((double) line[2 * i] - line[2 * i - 2]) * sx;
                double dy = ((double) line[2 * i + 1] - line[2 * i - 1]) * sy;
                lengths[i] = lengths[i - 1] + Math.sqrt(dx * dx + dy * dy);
            }
            for (int k = 0, b = 0; k < 5; k++) {
                double target = lengths[last] * k / 4;
                while (b < last && lengths[b] < target) b++;
                int a = Math.max(0, b - 1);
                double fraction = a == b ? 0 : (target - lengths[a]) / (lengths[b] - lengths[a]);
                double x = line[2 * a], y = line[2 * a + 1];
                x += fraction * (line[2 * b] - x);
                y += fraction * (line[2 * b + 1] - y);
                points[out++] = (int) Math.round((x - cx) * sx + 127.5);
                points[out++] = (int) Math.round((y - cy) * sy + 127.5);
            }
        }
        return out == points.length ? points : Arrays.copyOf(points, out);
    }

    // A horizontal followed by a downward stroke at its right endpoint is
    // often a single folded stroke (横折) with a pen lift at the corner.
    private static boolean splitCorner(float[] a, float[] b, double size) {
        int p = a.length - 2, q = b.length - 2;
        double dx = a[p] - a[0], dy = b[q + 1] - b[1];
        return dx > size * .15 && dy > size * .15 &&
            Math.abs(a[p + 1] - a[1]) < dx * .28 && Math.abs(b[q] - b[0]) < dy * .28 &&
            Math.abs(a[p] - b[0]) < size * .09 && Math.abs(a[p + 1] - b[1]) < size * .09;
    }

    private static int[] histogram(int[] points) {
        double[] bins = new double[FEATURES];
        for (int i = 2; i < points.length; i += 2) {
            if (i % STEP == 0) continue;
            int dx = points[i] - points[i - 2], dy = points[i + 1] - points[i - 1];
            double angle = (Math.atan2(dy, dx) * 4 / Math.PI + 4) % 4;
            int dir = (int) angle;
            double weight = Math.max(3, Math.sqrt(dx * dx + dy * dy));
            double x = Math.min(1.99999, (points[i] + points[i - 2]) / 255.0);
            double y = Math.min(1.99999, (points[i + 1] + points[i - 1]) / 255.0);
            for (int j = (int) y; j <= (int) y + 1; j++) {
                for (int k = (int) x; k <= (int) x + 1; k++) {
                    int base = 4 * (3 * j + k);
                    double vote = (1 - Math.abs(x - k)) * (1 - Math.abs(y - j)) * weight;
                    bins[base + dir] += vote * (1 - (angle - dir));
                    bins[base + (dir + 1) % 4] += vote * (angle - dir);
                }
            }
        }
        double squared = 0;
        for (double bin : bins) squared += bin * bin;
        double scale = 127 / Math.sqrt(squared);
        int[] features = new int[FEATURES];
        for (int i = 0; i < FEATURES; i++) features[i] = (int) Math.round(bins[i] * scale);
        return features;
    }

    /** Sorted primitive buffers keep lookups free from per-template allocation. */
    private static final class Ranking {
        final int[] indices, scores;
        int size;
        Ranking(int limit) {
            indices = new int[limit];
            scores = new int[limit];
        }
        void offer(int index, int score) {
            if (size == scores.length && score >= scores[size - 1]) return;
            int i = Math.min(size, scores.length - 1);
            while (i > 0 && score < scores[i - 1]) {
                indices[i] = indices[i - 1];
                scores[i] = scores[i - 1];
                i--;
            }
            indices[i] = index;
            scores[i] = score;
            if (size < scores.length) size++;
        }
    }
}
