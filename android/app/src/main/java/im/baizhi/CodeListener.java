package im.baizhi;

import android.app.Notification;
import android.app.NotificationManager;
import android.content.ComponentName;
import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.os.SystemClock;
import android.provider.Telephony;
import android.service.notification.NotificationListenerService;
import android.service.notification.StatusBarNotification;

/** Opt-in, process-local SMS code suggestion. Never enumerate existing notifications. */
public final class CodeListener extends NotificationListenerService
        implements SharedPreferences.OnSharedPreferenceChangeListener {
    private static final long LIFETIME = 5 * 60 * 1000L;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static volatile boolean connected;
    private static volatile Runnable listener;
    private static String code = "";
    private static long expires;
    private static final Runnable EXPIRE = CodeListener::clear;
    private static final Runnable CHANGED = () -> {
        Runnable callback = listener;
        if (callback != null) callback.run();
    };

    private SharedPreferences settings;
    private long enabledSince, newest;

    static void setListener(Runnable callback) {
        listener = callback;
    }

    private static boolean allowed(Context context) {
        if (!connected) return false;
        try {
            if (!context.getSharedPreferences("baizhi", MODE_PRIVATE).getBoolean("smsCode", false))
                return false;
            // Android 8.0 only supplies the system-managed connection callbacks.
            if (Build.VERSION.SDK_INT < 27) return true;
            NotificationManager manager = context.getSystemService(NotificationManager.class);
            return manager != null && manager.isNotificationListenerAccessGranted(
                new ComponentName(context, CodeListener.class));
        } catch (RuntimeException unavailable) {
            return false;
        }
    }

    static synchronized String current(Context context) {
        // elapsedRealtime includes deep sleep, unlike Handler delays.
        if (!code.isEmpty() && (SystemClock.elapsedRealtime() >= expires || !allowed(context))) clear();
        return code;
    }

    static synchronized void clear() {
        if (code.isEmpty()) return;
        code = "";
        expires = 0;
        MAIN.removeCallbacks(EXPIRE);
        notifyChange();
    }

    private static synchronized void publish(String digits, long remaining) {
        MAIN.removeCallbacks(EXPIRE);
        code = digits;
        expires = SystemClock.elapsedRealtime() + remaining;
        MAIN.postDelayed(EXPIRE, remaining);
        notifyChange();
    }

    private static void notifyChange() {
        MAIN.removeCallbacks(CHANGED);
        if (listener != null) MAIN.post(CHANGED);
    }

    @Override public void onCreate() {
        super.onCreate();
        settings = getSharedPreferences("baizhi", MODE_PRIVATE);
        settings.registerOnSharedPreferenceChangeListener(this);
    }

    private void resetWindow() {
        enabledSince = connected && settings.getBoolean("smsCode", false) ? System.currentTimeMillis() : 0;
        newest = 0;
        clear();
    }

    @Override public void onSharedPreferenceChanged(SharedPreferences prefs, String key) {
        if (key == null || "smsCode".equals(key)) resetWindow();
    }

    @Override public void onListenerConnected() {
        connected = true;
        resetWindow();
    }

    @Override public void onListenerDisconnected() {
        connected = false;
        resetWindow();
    }

    @Override public void onDestroy() {
        settings.unregisterOnSharedPreferenceChangeListener(this);
        connected = false;
        clear();
        super.onDestroy();
    }

    @Override public void onNotificationPosted(StatusBarNotification sbn) {
        if (enabledSince == 0 || sbn == null) return;
        if (!allowed(this)) { clear(); return; }
        if (!Process.myUserHandle().equals(sbn.getUser())) return;
        Notification n = sbn.getNotification();
        if (n == null || !Notification.CATEGORY_MESSAGE.equals(n.category) ||
                (n.flags & (Notification.FLAG_GROUP_SUMMARY | Notification.FLAG_ONGOING_EVENT)) != 0)
            return;
        long now = System.currentTimeMillis();
        long post = sbn.getPostTime();
        // A repost of an old conversation can have a fresh post time. Require
        // the message's own timestamp too, and never extend a duplicate's TTL.
        if (post < enabledSince || post > now || n.when < enabledSince || n.when > now ||
                n.when <= newest || now - Math.min(post, n.when) >= LIFETIME) return;
        try {
            String sms = Telephony.Sms.getDefaultSmsPackage(this);
            if (sms == null || !sms.equals(sbn.getPackageName())) return;
            newest = n.when;
            // Only use the visible message. Never fall back to conversation
            // history, alternate extras or actions if the system redacts it.
            CharSequence text = n.extras == null ? null : n.extras.getCharSequence(Notification.EXTRA_TEXT);
            if (text == null || text.length() > CodeParser.LIMIT) return;
            String digits = CodeParser.extract(text.toString());
            long remaining = LIFETIME - (System.currentTimeMillis() - Math.min(post, n.when));
            if (!digits.isEmpty() && remaining > 0 && remaining <= LIFETIME) publish(digits, remaining);
        } catch (RuntimeException ignored) {
            // An unavailable default SMS app or malformed notification must
            // neither disrupt typing nor put any notification data in logs.
        }
    }
}
