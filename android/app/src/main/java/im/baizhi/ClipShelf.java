package im.baizhi;

import android.content.ClipData;
import android.content.ClipDescription;
import android.content.ClipboardManager;
import android.content.Context;
import android.os.Build;
import android.os.PersistableBundle;
import android.view.Gravity;
import android.view.View;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.util.ArrayList;
import java.util.function.Consumer;
import java.util.regex.Pattern;
import static android.view.ViewGroup.LayoutParams.MATCH_PARENT;
import static android.view.ViewGroup.LayoutParams.WRAP_CONTENT;

/** A foreground snapshot, plus up to five explicitly retained items in this input session. */
final class ClipShelf {
    private final Context context;
    private final Consumer<String> paste;
    private final Session session = new Session();
    private LinearLayout panel;
    private int revision;

    ClipShelf(Context context, Consumer<String> callback) {
        this.context = context;
        paste = callback;
    }

    /** The only clipboard read. No URI coercion, listeners or delayed refresh. */
    View open(KeyViews ui) {
        dismiss();
        try {
            ClipboardManager manager = context.getSystemService(ClipboardManager.class);
            ClipData clip = manager == null ? null : manager.getPrimaryClip();
            if (clip != null && clip.getItemCount() > 0 &&
                    clip.getDescription().hasMimeType(ClipDescription.MIMETYPE_TEXT_PLAIN)) {
                CharSequence text = clip.getItemAt(0).getText();
                PersistableBundle extras = clip.getDescription().getExtras();
                // EXTRA_IS_SENSITIVE is also used by apps targeting versions below API 33.
                boolean marked = extras != null && extras.getBoolean("android.content.extra.IS_SENSITIVE", false);
                if (text != null) session.show(text.toString(), marked);
            }
        } catch (RuntimeException unavailable) {
            // An inaccessible clipboard must not expose the previous snapshot.
            session.dismiss();
        }

        panel = ui.line(!ui.compact);
        panel.setLayoutParams(new LinearLayout.LayoutParams(MATCH_PARENT, MATCH_PARENT));
        panel.setPadding(ui.dp(4), 0, ui.dp(4), ui.dp(3));
        panel.setSaveFromParentEnabled(false);
        panel.setImportantForAutofill(View.IMPORTANT_FOR_AUTOFILL_NO_EXCLUDE_DESCENDANTS);
        if (Build.VERSION.SDK_INT >= 29)
            panel.setImportantForContentCapture(View.IMPORTANT_FOR_CONTENT_CAPTURE_NO_EXCLUDE_DESCENDANTS);
        render(ui);
        return panel;
    }

    void dismiss() {
        revision++;
        session.dismiss();
        if (panel != null) panel.removeAllViews();
        panel = null;
    }

    void clear() {
        dismiss();
        session.history.clear();
    }

    // An already queued tap must never paste or retain a different snapshot.
    private Runnable guard(Runnable action) {
        int expected = revision;
        return () -> {
            if (panel != null && expected == revision) action.run();
        };
    }

    private void render(KeyViews ui) {
        if (panel == null) return;
        revision++;
        panel.removeAllViews();
        LinearLayout current = ui.line(true);
        LinearLayout saved = ui.line(true);
        if (ui.compact) {
            ui.add(panel, current, 1);
            ui.add(panel, saved, 1);
        } else {
            panel.addView(current, MATCH_PARENT, WRAP_CONTENT);
            panel.addView(saved, new LinearLayout.LayoutParams(MATCH_PARENT, 0, 1));
        }
        int height = ui.dp(ui.compact ? 36 : 39);
        String action = session.canSave() ? "保留本条" : "";
        if (session.current != null && session.history.contains(session.current)) action = "已保留";
        boolean hasCode = session.masked && !CodeParser.extract(session.current).isEmpty();
        current.addView(header(ui, "当前剪贴板", hasCode ? "粘贴验证码" : action,
            hasCode ? () -> paste.accept(CodeParser.extract(session.current)) : session.canSave() ? () -> {
            session.retain();
            render(ui);
        } : null), MATCH_PARENT, height);

        LinearLayout card = ui.line(false);
        boolean available = session.current != null;
        String text = !available ? "没有可粘贴的文本" :
            session.masked ? "••••••  仅可粘贴" : preview(session.current);
        TextView sample = ui.label(text, 15, !available || session.masked ? ui.muted : ui.ink);
        sample.setSingleLine(false);
        sample.setMaxLines(ui.compact ? 3 : 2);
        sample.setPadding(ui.dp(14), 0, ui.dp(6), 0);
        sample.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        ui.add(card, sample, 1);
        if (available) {
            card.addView(ui.label("粘贴", 15, ui.blue), ui.dp(64), MATCH_PARENT);
            ui.touch(card, ui.key, 3, 2, 12, guard(() -> paste.accept(session.current)));
        }
        current.addView(card, MATCH_PARENT, ui.compact ? MATCH_PARENT : ui.dp(60));

        int size = session.history.size();
        saved.addView(header(ui, "本次保留  " + size + " / " + Session.LIMIT,
            size == 0 ? "" : "清空", size == 0 ? null : () -> {
                session.history.clear();
                render(ui);
            }), MATCH_PARENT, height);

        if (size == 0) {
            saved.addView(ui.label("收起键盘后自动清空", 13, ui.muted), MATCH_PARENT, MATCH_PARENT);
            return;
        }
        ScrollView scroll = new ScrollView(context);
        LinearLayout rows = ui.line(true);
        for (int i = 0; i < size; i++) {
            final int index = i;
            LinearLayout line = ui.line(false);
            TextView item = ui.label(preview(session.history.get(i)), 15, ui.ink);
            item.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
            ui.touch(item, ui.key, 3, 2, 10, guard(() -> paste.accept(session.history.get(index))));
            item.setPadding(ui.dp(14), 0, ui.dp(10), 0);
            ui.add(line, item, 1);
            View delete = ui.icon(KeyViews.CANCEL, "删除第" + (i + 1) + "条", ui.muted, ui.function, guard(() -> {
                session.history.remove(index);
                render(ui);
            }));
            line.addView(delete, ui.dp(46), MATCH_PARENT);
            rows.addView(line, MATCH_PARENT, ui.dp(ui.compact ? 44 : 46));
        }
        scroll.addView(rows, MATCH_PARENT, WRAP_CONTENT);
        saved.addView(scroll, MATCH_PARENT, MATCH_PARENT);
    }

    private LinearLayout header(KeyViews ui, String title, String action, Runnable click) {
        LinearLayout row = ui.line(false);
        TextView label = ui.label(title, 13, ui.muted);
        label.setGravity(Gravity.START | Gravity.CENTER_VERTICAL);
        label.setPadding(ui.dp(10), 0, 0, 0);
        ui.add(row, label, 1);
        if (!action.isEmpty()) {
            TextView button = ui.label(action, 14, click == null ? ui.muted : ui.blue);
            if (click != null) ui.touch(button, 0, 3, 2, 9, guard(click));
            row.addView(button, ui.dp(96), MATCH_PARENT);
        }
        return row;
    }

    private static String preview(String text) {
        int end = Math.min(text.length(), 160);
        if (Character.isHighSurrogate(text.charAt(end - 1))) end--;
        String sample = text.substring(0, end).replace('\r', ' ').replace('\n', ' ').replace('\t', ' ');
        return end < text.length() ? sample + "…" : sample;
    }

    /** Independent of Android so retention rules can be tested on the host. */
    static final class Session {
        static final int LIMIT = 5;
        private static final Pattern SECRET = Pattern.compile(
            "验证码|校验码|动态码|安全码|密码|口令|私钥|密钥|身份证|银行卡|信用卡|"
            + "\\b(?:otp|pin|password|passcode|cvv|cvc|token|secret|bearer|private key|api[_ -]?key)\\b",
            Pattern.CASE_INSENSITIVE);
        final ArrayList<String> history = new ArrayList<>(LIMIT);
        String current;
        boolean masked;

        void dismiss() {
            current = null;
            masked = false;
        }

        void show(String text, boolean marked) {
            dismiss();
            if (text == null || text.isEmpty()) return;
            boolean hide = marked || looksSensitive(text);
            if (hide) history.remove(text);
            masked = hide;
            current = text;
        }

        boolean canSave() {
            return current != null && !masked && !history.contains(current);
        }

        void retain() {
            if (!canSave()) return;
            if (history.size() == LIMIT) history.remove(LIMIT - 1);
            history.add(0, current);
        }

        private static boolean looksSensitive(String text) {
            // Bound work on large clips and keep them out of the session cache.
            if (text.length() > 16384 || SECRET.matcher(text).find()) return true;
            String code = CodeParser.extract(text);
            if (code != null && !code.isEmpty()) return true;
            int digits = 0;
            boolean numeric = true;
            for (int i = 0; i < text.length();) {
                int c = text.codePointAt(i);
                i += Character.charCount(c);
                if (Character.isDigit(c)) {
                    // Mask possible card and ID numbers even with invalid check digits.
                    if (++digits >= 12) return true;
                } else if (!Character.isWhitespace(c) && !Character.isSpaceChar(c) &&
                           Character.getType(c) != Character.DASH_PUNCTUATION &&
                           Character.getType(c) != Character.FORMAT && c != '.' && c != '_') {
                    numeric = false;
                    digits = 0;
                }
            }
            return numeric && digits >= 4;
        }
    }
}
