package im.baizhi;

import android.content.Context;
import android.content.res.AssetManager;
import android.content.res.Configuration;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Path;
import android.os.Handler;
import android.os.Looper;
import android.util.TypedValue;
import android.view.MotionEvent;
import android.view.View;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.function.Consumer;

/** Single-character ink surface. The surrounding keyboard owns the candidate bar. */
final class InkPad extends View implements AutoCloseable {
    private static final int MAX_STROKES = 40;
    private final Paint pen = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint hint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Handler main = new Handler(Looper.getMainLooper());
    private final ExecutorService worker = Executors.newSingleThreadExecutor();
    private final Consumer<String[]> callback;
    private final ArrayList<float[]> strokes = new ArrayList<>();
    private final ArrayList<Path> paths = new ArrayList<>();
    private final float minDistance;
    private float[] buffer = new float[128];
    private int used;
    private Path active;
    private int pointer = -1;
    private boolean loadingStarted, failed;
    private volatile boolean closed;
    private volatile long generation;
    private InkRecognizer recognizer; // Read and written only on the worker thread.

    InkPad(Context context, Consumer<String[]> callback) {
        super(context);
        this.callback = callback;
        float dp = getResources().getDisplayMetrics().density;
        minDistance = .6f * dp;
        pen.setStyle(Paint.Style.STROKE);
        pen.setStrokeCap(Paint.Cap.ROUND);
        pen.setStrokeJoin(Paint.Join.ROUND);
        pen.setStrokeWidth(3.5f * dp);
        hint.setTextAlign(Paint.Align.CENTER);
        updateColors(getResources().getConfiguration());
        setContentDescription("单字手写区");
    }

    private void updateColors(Configuration config) {
        boolean dark = (config.uiMode & Configuration.UI_MODE_NIGHT_MASK) == Configuration.UI_MODE_NIGHT_YES;
        pen.setColor(dark ? 0xfff3f5f7 : 0xff212733);
        hint.setColor(dark ? 0x99f3f5f7 : 0x88212733);
        hint.setTextSize(TypedValue.applyDimension(TypedValue.COMPLEX_UNIT_SP, 14,
            getResources().getDisplayMetrics()));
    }

    @Override protected void onConfigurationChanged(Configuration config) {
        super.onConfigurationChanged(config);
        updateColors(config);
        invalidate();
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        // Loading on first use keeps the template table out of the pinyin path.
        if (loadingStarted || closed) return;
        loadingStarted = true;
        AssetManager assets = getResources().getAssets();
        worker.execute(() -> {
            try (InputStream in = assets.open("ink.bin", AssetManager.ACCESS_STREAMING)) {
                recognizer = new InkRecognizer(in);
            } catch (IOException error) {
                main.post(() -> {
                    if (closed) return;
                    failed = true;
                    clear();
                    callback.accept(new String[0]);
                });
            }
        });
    }

    @Override protected void onDraw(Canvas canvas) {
        super.onDraw(canvas);
        if (!hasInk()) {
            String text = failed ? "手写字库加载失败" : "在这里写一个字";
            canvas.drawText(text, getWidth() * .5f, (getHeight() - hint.ascent() - hint.descent()) * .5f, hint);
            return;
        }
        for (int i = 0; i < paths.size(); i++) {
            float[] line = strokes.get(i);
            if (line.length == 2) canvas.drawPoint(line[0], line[1], pen);
            else canvas.drawPath(paths.get(i), pen);
        }
        if (used == 2) canvas.drawPoint(buffer[0], buffer[1], pen);
        else if (active != null) canvas.drawPath(active, pen);
    }

    private void append(float x, float y) {
        x = Math.max(0, Math.min(x, getWidth()));
        y = Math.max(0, Math.min(y, getHeight()));
        if (used == 0) active.moveTo(x, y);
        else {
            float lastX = buffer[used - 2], lastY = buffer[used - 1];
            float dx = x - lastX, dy = y - lastY;
            if (dx * dx + dy * dy < minDistance * minDistance || used >= 8192) return;
            active.quadTo(lastX, lastY, (lastX + x) * .5f, (lastY + y) * .5f);
        }
        if (used == buffer.length) buffer = Arrays.copyOf(buffer, buffer.length * 2);
        buffer[used++] = x;
        buffer[used++] = y;
    }

    @Override public boolean onTouchEvent(MotionEvent event) {
        if (closed || failed || !isEnabled()) return false;
        int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_DOWN) {
            if (strokes.size() >= MAX_STROKES) return false;
            generation++;
            used = 0;
            pointer = event.getPointerId(0);
            active = new Path();
            append(event.getX(), event.getY());
            callback.accept(new String[0]); // Invalidate candidates for the previous stroke count.
        } else if (active == null) {
            return true;
        } else if (action == MotionEvent.ACTION_CANCEL) {
            resetActive();
            recognize();
        } else {
            int index = event.findPointerIndex(pointer);
            if (index < 0) return true;
            for (int i = 0; i < event.getHistorySize(); i++)
                append(event.getHistoricalX(index, i), event.getHistoricalY(index, i));
            append(event.getX(index), event.getY(index));
            if (action == MotionEvent.ACTION_UP ||
                (action == MotionEvent.ACTION_POINTER_UP && event.getActionIndex() == index)) {
                active.lineTo(buffer[used - 2], buffer[used - 1]);
                strokes.add(Arrays.copyOf(buffer, used));
                paths.add(active);
                resetActive();
                recognize();
            }
        }
        invalidate();
        return true;
    }

    private void resetActive() {
        used = 0;
        pointer = -1;
        active = null;
    }

    private void recognize() {
        long request = ++generation;
        if (strokes.isEmpty()) {
            callback.accept(new String[0]);
            return;
        }
        // Completed arrays never change. Copy only the list; a new stroke or a
        // keyboard switch makes this generation stale even after a main.post.
        ArrayList<float[]> snapshot = new ArrayList<>(strokes);
        worker.execute(() -> {
            if (closed || generation != request || recognizer == null) return;
            String[] results = recognizer.recognize(snapshot, 12);
            main.post(() -> {
                if (!closed && generation == request) callback.accept(results);
            });
        });
    }

    boolean hasInk() {
        return active != null || !strokes.isEmpty();
    }

    void undo() {
        if (closed || !hasInk()) return;
        if (active != null) resetActive();
        else {
            strokes.remove(strokes.size() - 1);
            paths.remove(paths.size() - 1);
        }
        invalidate();
        recognize();
    }

    /** The keyboard clears its own candidates on mode changes and commits. */
    void clear() {
        generation++;
        resetActive();
        strokes.clear();
        paths.clear();
        invalidate();
    }

    @Override public void close() {
        closed = true;
        clear();
        worker.shutdownNow();
        main.removeCallbacksAndMessages(null);
    }
}
