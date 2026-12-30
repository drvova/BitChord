package com.music.bitchord.blood;

import android.app.KeyguardManager;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.Uri;
import android.provider.Settings;
import android.util.Log;

/**
 * When the player stands over the phone's lock screen. Android has nothing to put in its place, so LockActivity is a window over
 * it, and the PIN and the fingerprint stay where they are. It opens as the screen goes dark, to be there when it lights up.
 */
final class Lock extends BroadcastReceiver {
    /** Its window, when it is open. */
    static LockActivity on;
    /** The listener put it away, for as long as the phone stays locked. */
    static boolean away;

    void listen(Context c) {
        IntentFilter f = new IntentFilter(Intent.ACTION_SCREEN_OFF);
        f.addAction(Intent.ACTION_SCREEN_ON);
        f.addAction(Intent.ACTION_USER_PRESENT);
        c.registerReceiver(this, f);
    }

    @Override public void onReceive(Context c, Intent i) {
        String what = i.getAction() == null ? "" : i.getAction();
        if (!what.equals(Intent.ACTION_SCREEN_ON)) away = false;
        if (what.equals(Intent.ACTION_USER_PRESENT)) { if (on != null) on.leave(); return; }
        if (away || on != null || !wanted(c, MainActivity.on == null ? null : MainActivity.Card.read())) return;
        // By then the phone may be locked, a few seconds after it went dark, or may not be.
        if (what.equals(Intent.ACTION_SCREEN_ON) && !locked(c)) return;
        try {
            c.startActivity(new Intent(c, LockActivity.class)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION | Intent.FLAG_ACTIVITY_EXCLUDE_FROM_RECENTS | Intent.FLAG_ACTIVITY_SINGLE_TOP));
        } catch (RuntimeException e) {
            Log.w("BitChord", "no player over the lock screen", e);
        }
    }

    static boolean wanted(Context c, MainActivity.Card card) {
        return card != null && card.lock(0) && (card.playing() || card.lock(1)) && allowed(c);
    }
    static boolean locked(Context c) { return c.getSystemService(KeyguardManager.class).isKeyguardLocked(); }

    /** Only an app that may draw over others can open a window by itself. */
    static boolean allowed(Context c) { return Settings.canDrawOverlays(c); }

    /** The page of the system where the listener allows it. */
    static void ask(Context c) {
        if (allowed(c)) return;
        try {
            c.startActivity(new Intent(Settings.ACTION_MANAGE_OVERLAY_PERMISSION, Uri.fromParts("package", c.getPackageName(), null)).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (RuntimeException e) {
            Log.w("BitChord", "no page to allow it", e);
        }
    }
}
