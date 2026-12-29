package com.music.bitchord.blood;

import android.app.Activity;
import android.content.pm.PackageManager;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.util.Log;
import java.nio.charset.StandardCharsets;

/**
 * Shows the song in Discord, through Discord's app on this phone and its Social SDK. app/discord.blood says what and when. The SDK is only in
 * builds that were given one: see build.sh. Its calls may wait for the other app, so they have a thread of their own.
 */
final class Discord {
    /** What `Phone.discord` is told, HERE every time there is nothing else: the app may not have been open before. */
    static final int WAITING = 0, HERE = 1, TAKEN = 2, NONE = 3, REFUSED = 4;
    /** How long Discord has for an answer, how often to look for it, and how often while a card is up. */
    static final int PATIENCE = 4000, SOON = 100, LATER = 500;

    // In presence.cpp.
    static native void show(long app, byte[] title, byte[] artist, byte[] art, byte[] link, long from, long to);
    static native void clear();
    static native int turn();

    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    /** Set once it is known whether this build has the SDK. */
    private static Boolean here;
    private static Handler work;
    /** What the app is told next. */
    private static int news = HERE;

    private Discord() {}

    private static boolean here(Activity a) {
        if (here == null) here = load(a);
        return here;
    }
    static boolean load(Activity a) {
        try {
            Class<?> sdk = Class.forName("com.discord.socialsdk.DiscordSocialSdkInit");
            System.loadLibrary("presence");
            sdk.getMethod("setEngineActivity", Activity.class).invoke(null, a);
            return true;
        } catch (ClassNotFoundException e) {
            return false;
        } catch (ReflectiveOperationException | LinkageError e) {
            Log.w("BitChord", "Discord's SDK doesn't work here", e);
            return false;
        }
    }

    /** Called several times a second, on the main thread. */
    static void look(Activity a) {
        if (!here(a)) return;
        if (work == null) {
            HandlerThread t = new HandlerThread("discord");
            t.start();
            work = new Handler(t.getLooper());
        }
        byte[] raw = MainActivity.discord(news, System.currentTimeMillis());
        news = HERE;
        if (raw == null || raw.length == 0) return;
        String said = new String(raw, StandardCharsets.UTF_8);
        if (said.equals("off")) { work.post(Discord::end); return; }
        String[] card = said.split("\n", -1);
        if (card.length != 7) return;
        if (!installed(a)) { news = NONE; work.post(Discord::end); return; }
        work.post(() -> begin(card));
    }

    private static boolean installed(Activity a) {
        try { return a.getPackageManager().getApplicationInfo("com.discord", 0).enabled; } catch (PackageManager.NameNotFoundException e) { return false; }
    }

    /** The window is gone, and with it the music. */
    static void close() {
        if (work != null) work.post(Discord::end);
        news = HERE;
        // The SDK is to know the next window.
        here = null;
    }

    // On its own thread.

    private static long since;
    private static boolean asking, up;
    private static final Runnable turn = Discord::again;

    private static byte[] bytes(String s) { return s.getBytes(StandardCharsets.UTF_8); }
    private static void begin(String[] c) {
        show(Long.parseLong(c[0]), bytes(c[1]), bytes(c[2]), bytes(c[3]), bytes(c[4]), Long.parseLong(c[5]), Long.parseLong(c[6]));
        since = android.os.SystemClock.uptimeMillis();
        asking = up = true;
        again();
    }
    private static void again() {
        work.removeCallbacks(turn);
        int answer = turn();
        boolean late = android.os.SystemClock.uptimeMillis() - since > PATIENCE;
        if (asking && (answer != WAITING || late)) {
            asking = false;
            int said = answer == TAKEN ? TAKEN : REFUSED;
            up = said == TAKEN;
            if (!up) clear();
            MAIN.post(() -> news = said);
        }
        // After the last card it gets a moment more, so that Discord hears of it.
        if (up || !late) work.postDelayed(turn, asking ? SOON : LATER);
    }
    private static void end() {
        if (!up) return;
        clear();
        asking = up = false;
        since = android.os.SystemClock.uptimeMillis();
        again();
    }
}
