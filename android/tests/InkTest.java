package im.baizhi;

import java.io.ByteArrayInputStream;
import java.io.DataInputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashSet;
import java.util.List;
import java.util.Random;

public final class InkTest {
    // Independently drawn examples on a 10x10 touch grid. Each pair is x,y.
    private static final String[] CASES = {
        "一 05 35 85", "二 12 82/08 98", "三 11 81/24 74/08 98",
        "十 04 94/50 59", "十 49 40/93 03", "人 50 43 35 17 09/44 66 98",
        "大 03 93/50 44 26 08/44 66 98", "土 13 83/50 58/08 98",
        "口 11 18/11 81 88/18 88", "口 11 18/11 81/81 88/18 88",
        "日 11 19/11 81 89/15 85/19 89", "中 12 17/12 82 87/17 87/50 59",
        "木 03 93/50 59/43 25 08/53 76 98", "水 50 49 38/04 34 26 08/92 64/54 76 98",
        "白 40 22/12 19/12 82 89/15 85/19 89", "王 11 81/51 58/14 84/08 98",
        "田 11 19/11 81 89/14 84/51 59/19 89", "山 50 58/13 18 88/83 89",
        "你 30 13 04/23 29/60 42 34/52 92 83/65 69 58/45 37/85 97",
        "好 20 06 46 48/01 41 35 17 09/04 54/51 91 63/63 79 59/44 94",
        "国 00 09/00 90 99/22 72/24 74/52 57/65 76/17 87/09 99",
        "我 41 02/04 94/22 29 18/07 45/60 65 77 99 97/94 68 49/71 82",
        "纸 20 02 22/32 05 35/08 37/90 52/52 59 77/54 94/71 76 98 97",
        "天 11 81/04 94/51 44 26 08/54 77 98",
        "本 03 93/50 59/44 26 08/54 77 98/27 77",
        "明 01 08/01 41 48/04 44/07 47/60 66 49/60 90 99 89/63 93/66 96",
        "永 30 51/23 53 59 48/05 35 17 08/93 65/55 77 98",
        "上 50 58/53 83/08 98", "下 01 91/51 59/54 86",
        "生 30 04/22 82/50 58/15 85/08 98"
    };

    private static List<float[]> draw(String value) {
        List<float[]> strokes = new ArrayList<>();
        for (String line : value.substring(2).split("/")) {
            String digits = line.replace(" ", "");
            float[] points = new float[digits.length()];
            for (int i = 0; i < digits.length(); i++)
                points[i] = 140 + (digits.charAt(i) - '0') * (i % 2 == 0 ? 30 : 36);
            strokes.add(points);
        }
        return strokes;
    }

    private static void require(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static void invalid(byte[] bytes) throws Exception {
        try {
            new InkRecognizer(new ByteArrayInputStream(bytes));
            throw new AssertionError("accepted broken ink data");
        } catch (IOException expected) { }
    }

    // Synthetic stress test, separate from the independent hand-drawn cases.
    // Track both groups so the common-character prior cannot silently suppress
    // accurate matches for less frequent characters.
    private static void perturbTemplates(InkRecognizer ink, byte[] bytes) throws IOException {
        DataInputStream in = new DataInputStream(new ByteArrayInputStream(bytes));
        in.readInt();
        int notice = in.readUnsignedShort(), count = in.readUnsignedShort();
        in.skipBytes(8 + notice);
        Random random = new Random(1234);
        int[] total = new int[2], top6 = new int[2];
        for (int i = 0; i < count; i++) {
            String ch = String.valueOf(in.readChar());
            int common = in.readUnsignedByte(), n = in.readUnsignedByte();
            in.skipBytes(36);
            List<float[]> lines = new ArrayList<>();
            float scale = (float) (.85 + random.nextDouble() * .3);
            float slant = (float) (.08 - random.nextDouble() * .16);
            for (int j = 0; j < n; j++) {
                float[] line = new float[10];
                int dx = random.nextInt(19) - 9, dy = random.nextInt(19) - 9;
                for (int k = 0; k < 10; k += 2) {
                    int x = in.readUnsignedByte(), y = in.readUnsignedByte();
                    line[k] = x * scale + y * slant + dx + random.nextInt(7) - 3;
                    line[k + 1] = y + dy + random.nextInt(7) - 3;
                }
                lines.add(line);
            }
            total[common]++;
            if (Arrays.asList(ink.recognize(lines, 6)).contains(ch)) top6[common]++;
        }
        require(total[1] == 3755 && count == 9574, "character coverage");
        for (int i = 0; i <= 1; i++) {
            System.out.printf("Perturbed templates, common=%d: %d/%d top six%n", i, top6[i], total[i]);
            require(top6[i] * 100 >= total[i] * 98, "template matching regression");
        }
    }

    public static void main(String[] args) throws Exception {
        byte[] bytes = Files.readAllBytes(Paths.get(args[0]));
        InkRecognizer ink = new InkRecognizer(new ByteArrayInputStream(bytes));
        int top1 = 0, top5 = 0;
        for (String example : CASES) {
            List<float[]> strokes = draw(example);
            String[] result = ink.recognize(strokes, 10);
            int rank = Arrays.asList(result).indexOf(example.substring(0, 1));
            if (rank == 0) top1++;
            if (rank >= 0 && rank < 5) top5++;
            System.out.println(example.charAt(0) + " " + String.join("", result) + " #" + (rank + 1));
            require(new HashSet<>(Arrays.asList(result)).size() == result.length, "duplicate results");
            for (float[] line : strokes) for (int k = 0; k < line.length; k++)
                line[k] = 2 * line[k] + (k % 2 == 0 ? -800 : 360);
            require(Arrays.equals(result, ink.recognize(strokes, 10)), "translation / scale changed results");
        }
        System.out.printf("Ink: %d examples, %d first, %d top five%n", CASES.length, top1, top5);
        require(top1 >= 27 && top5 == CASES.length, "recognition regression");
        require(ink.recognize(null, 10).length == 0, "null");
        require(ink.recognize(Collections.emptyList(), 10).length == 0, "empty");
        require(ink.recognize(Collections.singletonList(new float[] {1, 1}), 10).length == 0, "dot");
        require(ink.recognize(Collections.singletonList(new float[] {1, 2, 3}), 10).length == 0, "odd");
        require(ink.recognize(Collections.singletonList(new float[] {1, 2, Float.NaN, 0}), 10).length == 0, "nan");
        require(ink.recognize(Collections.nCopies(41, new float[] {1, 2, 3, 4}), 10).length == 0, "oversize");
        require(ink.recognize(draw(CASES[0]), 0).length == 0, "zero limit");
        require(ink.recognize(draw(CASES[10]), Integer.MAX_VALUE).length == 32, "result bound");
        require(ink.recognize(draw("十 03 03 93/50 59 59"), 1)[0].equals("十"), "repeated points");
        if (args.length > 1 && args[1].equals("--all")) perturbTemplates(ink, bytes);
        invalid(Arrays.copyOf(bytes, bytes.length - 1));
        bytes[bytes.length - 1] ^= 1;
        invalid(bytes);
        bytes[0] = 0;
        invalid(bytes);

        List<float[]> sample = draw("明 01 08/01 41 48/04 44/07 47/60 66 49/60 90 99 89/63 93/66 96");
        long[] times = new long[200];
        for (int i = -100; i < times.length; i++) {
            long start = System.nanoTime();
            require(ink.recognize(sample, 10).length == 10, "result count");
            if (i >= 0) times[i] = System.nanoTime() - start;
        }
        Arrays.sort(times);
        System.out.printf("Desktop JVM, eight strokes: median %.3f ms, p95 %.3f ms%n", times[100] / 1e6, times[189] / 1e6);
    }
}
