package com.music.bitchord.blood;

import android.Manifest;
import android.app.Activity;
import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.content.pm.ServiceInfo;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;
import android.util.Log;
import java.nio.charset.StandardCharsets;

/**
 * Keeps the app going while songs are downloaded, and says so: the Kotlin app's service of that name. It
 * downloads nothing itself. MainActivity calls the app on, as it does for the music, for as long as this is here.
 * It knows nothing of PlaybackService, nor that of it: either can come and go.
 */
public final class DownloadService extends Service {
    private static final String CHANNEL = "downloads", CANCEL_ALL = "cancel", HIDE = "hide";
    private static final int ID = 2, PAUSED = 3;
    /** How long nothing may move before it gives up, and the most that the phone is kept awake for it. */
    static final long PATIENCE = 10 * 60 * 1000;

    /** What `Phone.work` is told. */
    static final int ASK = 0, CANCEL = 1, OFFLINE = 2, ONLINE = 3;

    static DownloadService on;
    /** Asked for, and not here yet. */
    static boolean starting;
    /** Android said no. It isn't asked again before the app was in sight. */
    private static boolean refused;

    private PowerManager.WakeLock awake;
    private ConnectivityManager net;
    /** What was here at the last look, and when that changed. */
    private String moved = "", shown = "";
    private long since, told;
    private boolean waiting, hidden;

    /** What is left to do: `Phone.work`. */
    static final class Work {
        String title, artist;
        boolean song;
        long here, size;
        /** How many come after it, and what they wait for: 1 is any network, 2 is Wi-Fi. */
        int left, waits;

        static Work read() { return MainActivity.on == null ? null : parse(MainActivity.work(ASK)); }

        static Work parse(byte[] raw) {
            if (raw == null) return null;
            String[] lines = new String(raw, StandardCharsets.UTF_8).split("\n", -1);
            if (lines.length != 7) return null;
            Work w = new Work();
            w.song = lines[0].equals("song");
            w.title = lines[1];
            w.artist = lines[2];
            w.here = Long.parseLong(lines[3]);
            w.size = Long.parseLong(lines[4]);
            w.left = Integer.parseInt(lines[5]);
            w.waits = Integer.parseInt(lines[6]);
            return w;
        }
    }

    /**
     * Has the service there when there is something for it, and brings it up to date. Called several times a second. True while it
     * keeps something coming in. Android lets it start only while the app is in sight, or `leaving` that very moment. A
     * backup takes seconds, so only that moment is one to start it for.
     */
    static boolean look(Activity a, boolean away, boolean leaving) {
        Work w = Work.read();
        if (w != null && on == null && !starting && !refused && (leaving || (!away && w.song))) {
            start(a);
            if (w.song && !away) ask(a);
        }
        if (on != null) on.show(w, away && !leaving);
        return w != null && w.waits == 0 && (on != null || starting);
    }

    /** It is here, or about to be, and waits for a network. */
    static boolean waits() { return on != null || starting; }

    /** The app is in sight again. */
    static void back(Context c) {
        refused = false;
        c.getSystemService(NotificationManager.class).cancel(PAUSED);
    }

    /** Nothing calls the app on from here: says that there would be something left. */
    static void left(Context c) {
        Work w = Work.read();
        if (w == null || !w.song) return;
        NotificationManager all = channel(c);
        all.notify(PAUSED, new Notification.Builder(c, CHANNEL).setSmallIcon(R.drawable.ic_notification_logo)
            .setContentTitle("Downloads are paused")
            .setContentText((w.left == 0 ? "1 song is" : w.left + 1 + " songs are") + " left. Open BitChord to go on")
            .setContentIntent(open(c)).setAutoCancel(true).setOnlyAlertOnce(true).build());
    }

    private static void start(Context c) {
        try {
            c.startForegroundService(new Intent(c, DownloadService.class));
            starting = true;
        } catch (IllegalStateException e) {
            // They go on for as long as something else keeps the app going, and otherwise when it is opened again.
            refused = true;
            Log.w("BitChord", "no background download", e);
        }
    }

    /** Without a yes it downloads all the same: the notification is only among the system's running apps then. Asked once. */
    private static void ask(Activity a) {
        if (Build.VERSION.SDK_INT < 33 || a.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) == PackageManager.PERMISSION_GRANTED) return;
        SharedPreferences kept = a.getSharedPreferences("asked", Context.MODE_PRIVATE);
        if (kept.getBoolean("notifications", false)) return;
        kept.edit().putBoolean("notifications", true).apply();
        a.requestPermissions(new String[] { Manifest.permission.POST_NOTIFICATIONS }, 1);
    }

    /** With the processor asleep nobody looks, so the system says when a network is back. */
    private final ConnectivityManager.NetworkCallback networks = new ConnectivityManager.NetworkCallback() {
        @Override public void onAvailable(Network n) { changed(); }
        @Override public void onCapabilitiesChanged(Network n, NetworkCapabilities c) { changed(); }
        private void changed() { if (waiting && on != null && MainActivity.on != null) MainActivity.on.order(MainActivity.NONE, 0); }
    };

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public void onCreate() {
        on = this;
        starting = false;
        channel(this);
        awake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "BitChord:download");
        awake.setReferenceCounted(false);
        since = SystemClock.elapsedRealtime();
        Work w = Work.read();
        // Android wants this within seconds of the start, whatever has become of the downloads.
        try {
            if (Build.VERSION.SDK_INT >= 29) startForeground(ID, notification(w), ServiceInfo.FOREGROUND_SERVICE_TYPE_DATA_SYNC);
            else startForeground(ID, notification(w));
        } catch (IllegalStateException e) {
            // The day's six hours are used up, say.
            Log.w("BitChord", "no background download", e);
            refused = true;
            quit();
            return;
        }
        net = getSystemService(ConnectivityManager.class);
        net.registerDefaultNetworkCallback(networks, new Handler(Looper.getMainLooper()));
        show(w, false);
    }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        String what = i == null ? null : i.getAction();
        if (HIDE.equals(what)) hidden = true;
        if (CANCEL_ALL.equals(what) && MainActivity.on != null) {
            MainActivity.work(CANCEL);
            MainActivity.on.order(MainActivity.NONE, 0);
        }
        return START_NOT_STICKY;
    }

    /** Swiped away, the app closes, and with it what is under way. The rest is written down, and goes on when it is opened again. */
    @Override public void onTaskRemoved(Intent i) { quit(); }

    /** Android 15 gives this six hours a day out of sight, and then seconds to stop. */
    @Override public void onTimeout(int id, int type) { quit(); }

    @Override public void onDestroy() {
        if (on == this) on = null;
        starting = false;
        awake.release();
        if (net != null) net.unregisterNetworkCallback(networks);
    }

    /** The next look finds it gone, and may start another. */
    private void quit() {
        if (on == this) on = null;
        awake.release();
        stopForeground(STOP_FOREGROUND_REMOVE);
        stopSelf();
    }

    private void show(Work w, boolean away) {
        if (w == null) { quit(); return; }
        long now = SystemClock.elapsedRealtime();
        waiting = w.waits != 0;
        String here = w.title + "\n" + w.here + "\n" + w.size + "\n" + w.waits;
        if (!here.equals(moved) || !away) {
            moved = here;
            since = now;
            if (!waiting) awake.acquire(PATIENCE);
        }
        if (waiting) awake.release();
        if (now - since > PATIENCE) { quit(); return; }
        String song = w.title + "\n" + w.left + "\n" + w.waits, text = song + "\n" + percent(w);
        // Android drops what comes too often.
        if (hidden || text.equals(shown) || (shown.startsWith(song + "\n") && now - told < 1000)) return;
        shown = text;
        told = now;
        getSystemService(NotificationManager.class).notify(ID, notification(w));
    }

    private static int percent(Work w) { return w.size <= 0 ? 0 : (int) (w.here * 100 / w.size); }

    private static NotificationManager channel(Context c) {
        NotificationManager all = c.getSystemService(NotificationManager.class);
        NotificationChannel one = new NotificationChannel(CHANNEL, "Downloads", NotificationManager.IMPORTANCE_LOW);
        one.setDescription("Songs being saved to your music folder");
        one.setShowBadge(false);
        all.createNotificationChannel(one);
        return all;
    }

    private static PendingIntent open(Context c) {
        return PendingIntent.getActivity(c, 0, new Intent(c, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
    }

    private PendingIntent ask(String what) {
        return PendingIntent.getService(this, 0, new Intent(this, DownloadService.class).setAction(what), PendingIntent.FLAG_IMMUTABLE);
    }

    private Notification notification(Work w) {
        Notification.Builder b = new Notification.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_notification_logo)
            .setContentIntent(open(this))
            .setCategory(Notification.CATEGORY_PROGRESS)
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setOnlyAlertOnce(true)
            .setOngoing(true)
            .setShowWhen(false)
            // One that was swept away stays away.
            .setDeleteIntent(ask(HIDE));
        if (w == null || !w.song) return b.setContentTitle(w == null ? "Downloading" : "Backing up to Google Drive").setProgress(0, 0, true).build();
        String about = w.waits == 1 ? "Waiting for a network" : w.waits == 2 ? "Waiting for Wi-Fi" : w.artist;
        if (w.left > 0) about += (about.isEmpty() ? "" : " · ") + w.left + " more queued";
        return b.setContentTitle(w.title).setContentText(about)
            .setProgress(100, percent(w), w.size <= 0)
            .addAction(new Notification.Action.Builder(null, "Cancel", ask(CANCEL_ALL)).build())
            .build();
    }
}
