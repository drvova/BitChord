package com.music.bitchord.blood;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.content.pm.ServiceInfo;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.Icon;
import android.media.AudioAttributes;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.media.MediaMetadata;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.net.wifi.WifiManager;
import android.os.Build;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.SystemClock;
import android.util.Log;

/**
 * Keeps the music going while the app is out of sight, and is what the lock screen, headsets and the
 * notification talk to. It decides nothing: every button becomes an order to the app.
 */
public final class PlaybackService extends Service {
    private static final String CHANNEL = "playback";
    private static final int ID = 1;
    /** How long a paused song keeps the notification. */
    private static final long PATIENCE = 10 * 60 * 1000;

    static PlaybackService on;
    /** Asked for, and not here yet. */
    static boolean starting;

    private final Lock lock = new Lock();
    private MediaSession session;
    private AudioManager audio;
    private AudioFocusRequest focus;
    private PowerManager.WakeLock awake;
    private WifiManager.WifiLock wifi;
    private boolean focused, resume, noisy, held;
    /** The volume keys turn the watch's volume. */
    private android.media.VolumeProvider far;
    private String shown = "";
    private Bitmap art;
    /** The song `art` is for, and how often its cover has been looked for. */
    private String artOf = "";
    private int looks;
    private long quiet;
    /** The song was asked back from the watch, to stop after it. */
    private boolean leaving;
    /** What the system was last told of the position, and when. */
    private int toldBits = -1;
    private long told, toldAt;
    /** The queue as the session has it, the playing song's place in it, and what it was read for, and when. */
    private String line = "", lineOf = "";
    private long place = -1, lined;

    static void start(Context c) {
        if (starting) return;
        try {
            c.startForegroundService(new Intent(c, PlaybackService.class));
            starting = true;
        } catch (IllegalStateException e) {
            // Out of sight already, and Android won't have it. The song plays until the app is stopped.
            Log.w("BitChord", "no background playback", e);
        }
    }

    private static void order(int order, double seconds) {
        if (MainActivity.on != null) MainActivity.on.order(order, seconds);
    }

    private final BroadcastReceiver unplugged = new BroadcastReceiver() {
        @Override public void onReceive(Context c, Intent i) { order(MainActivity.HUSH, 0); }
    };

    /** The listener paused it, so the end of a call is no reason to go on. */
    static void stays() { if (on != null) on.resume = false; }

    @Override public IBinder onBind(Intent i) { return null; }

    @Override public void onCreate() {
        on = this;
        starting = false;
        getSystemService(NotificationManager.class).createNotificationChannel(
            new NotificationChannel(CHANNEL, "Playback", NotificationManager.IMPORTANCE_LOW));
        session = Controls.hold(this);
        audio = getSystemService(AudioManager.class);
        focus = new AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
            .setAudioAttributes(new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build())
            .setOnAudioFocusChangeListener(this::focusChanged).build();
        awake = getSystemService(PowerManager.class).newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "BitChord:playback");
        awake.setReferenceCounted(false);
        wifi = getApplicationContext().getSystemService(WifiManager.class).createWifiLock(WifiManager.WIFI_MODE_FULL_HIGH_PERF, "BitChord:playback");
        wifi.setReferenceCounted(false);
        quiet = SystemClock.elapsedRealtime();
        lock.listen(this);
        // Android wants this within seconds of the start, whatever has become of the song.
        foreground(notification(MainActivity.Card.read()));
        show(MainActivity.Card.read());
    }

    @Override public int onStartCommand(Intent i, int flags, int id) {
        if (i != null && i.getAction() != null) order(Integer.parseInt(i.getAction()), 0);
        return START_NOT_STICKY;
    }

    @Override public void onTaskRemoved(Intent i) { stopSelf(); }

    @Override public void onDestroy() {
        on = null;
        starting = false;
        hold(false, false);
        unregisterReceiver(lock);
        if (Lock.on != null) Lock.on.leave();
        audio.abandonAudioFocusRequest(focus);
        Controls.letGo();
        stopForeground(STOP_FOREGROUND_REMOVE);
    }

    private void focusChanged(int change) {
        if (change == AudioManager.AUDIOFOCUS_GAIN) {
            focused = true;
            if (resume) order(MainActivity.PLAY, 0);
            resume = false;
        } else if (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT) {
            // A call gives it back; another player doesn't. A lower volume for a while is Android's own doing.
            MainActivity.Card card = MainActivity.Card.read();
            focused = false;
            resume = change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT && card != null && card.playing();
            order(MainActivity.HUSH, 0);
        }
    }

    /** What is held only while a song plays. */
    private void hold(boolean playing, boolean here) {
        if (playing) { awake.acquire(PATIENCE); wifi.acquire(); } else { awake.release(); wifi.release(); }
        held = playing;
        // On the watch it is no matter what is pulled out of the phone.
        here &= playing;
        if (here == noisy) return;
        noisy = here;
        if (here) registerReceiver(unplugged, new IntentFilter(AudioManager.ACTION_AUDIO_BECOMING_NOISY));
        else unregisterReceiver(unplugged);
    }

    /** Brings everything outside the app up to date. Called several times a second. */
    void show(MainActivity.Card card) {
        long now = SystemClock.elapsedRealtime();
        boolean playing = card != null && card.playing(), here = card == null || !card.onWatch();
        if (playing) { quiet = now; leaving = false; }
        if (card == null || now - quiet > PATIENCE) {
            // The watch has only this phone to get its songs from, so without it the song waits here.
            // The app hears of that after this, and then there is no more to do.
            if (here) stopSelf(); else if (!leaving) { leaving = true; Wrist.tell("back\t0"); }
            return;
        }
        if (!here && focused) { audio.abandonAudioFocusRequest(focus); focused = resume = false; }
        volume(here);
        if (playing && here && !focused) {
            focused = audio.requestAudioFocus(focus) == AudioManager.AUDIOFOCUS_REQUEST_GRANTED;
            // During a call, say.
            if (!focused) { order(MainActivity.HUSH, 0); return; }
        }
        if (playing || held) hold(playing, here);
        tell(card, now);
        String song = about(card);
        if (!song.equals(artOf)) { artOf = song; art = null; looks = 0; }
        // From the network it takes a moment, and some songs have none.
        if (art == null && looks < 40) {
            looks++;
            byte[] cover = MainActivity.picture();
            if (cover != null) art = shrunk(cover);
        }
        String text = song + "\n" + playing + "\n" + (art != null);
        if (text.equals(shown)) return;
        shown = text;
        MediaMetadata.Builder about = new MediaMetadata.Builder()
            .putString(MediaMetadata.METADATA_KEY_TITLE, card.title).putString(MediaMetadata.METADATA_KEY_ARTIST, card.artist);
        if (!card.live()) about.putLong(MediaMetadata.METADATA_KEY_DURATION, card.duration);
        if (art != null) about.putBitmap(MediaMetadata.METADATA_KEY_ALBUM_ART, art);
        session.setMetadata(about.build());
        getSystemService(NotificationManager.class).notify(ID, notification(card));
    }

    private void volume(boolean here) {
        if (here || Wrist.most <= 0) {
            if (far != null && here) { far = null; session.setPlaybackToLocal(focus.getAudioAttributes()); }
            return;
        }
        if (far == null || far.getMaxVolume() != Wrist.most) {
            far = new android.media.VolumeProvider(android.media.VolumeProvider.VOLUME_CONTROL_ABSOLUTE, Wrist.most, Wrist.level) {
                @Override public void onSetVolumeTo(int to) { Wrist.volume(PlaybackService.this, "=" + to); }
                @Override public void onAdjustVolume(int by) { if (by != 0) Wrist.volume(PlaybackService.this, by > 0 ? "+" + by : "" + by); }
            };
            session.setPlaybackToRemote(far);
        } else if (far.getCurrentVolume() != Wrist.level) far.setCurrentVolume(Wrist.level);
    }

    /** The cover of a song, once it is here. */
    Bitmap cover(MainActivity.Card card) { return card != null && artOf.equals(about(card)) ? art : null; }
    private static String about(MainActivity.Card card) { return card.title + "\n" + card.artist + "\n" + card.duration; }

    /** The system counts on by itself, so it is told of a change and not of every second. */
    private void tell(MainActivity.Card card, long now) {
        boolean runs = card.playing() && !card.loading();
        long expected = told + (runs ? (long) ((now - toldAt) * card.speed()) : 0);
        line(card, now);
        if (card.bits == toldBits && (card.live() || Math.abs(card.position - expected) < 1500)) return;
        toldBits = card.bits;
        told = card.position;
        toldAt = now;
        long can = PlaybackState.ACTION_PLAY | PlaybackState.ACTION_PAUSE | PlaybackState.ACTION_PLAY_PAUSE | PlaybackState.ACTION_STOP
            | PlaybackState.ACTION_SKIP_TO_NEXT | PlaybackState.ACTION_SKIP_TO_PREVIOUS | (card.live() ? 0 : PlaybackState.ACTION_SEEK_TO);
        can |= PlaybackState.ACTION_PLAY_FROM_MEDIA_ID | PlaybackState.ACTION_PLAY_FROM_SEARCH | PlaybackState.ACTION_SKIP_TO_QUEUE_ITEM;
        PlaybackState.Builder state = new PlaybackState.Builder().setActions(can).setActiveQueueItemId(place)
            .addCustomAction(Controls.LIKE, card.liked() ? "Unlike" : "Like", card.liked() ? R.drawable.ic_notification_star_filled : R.drawable.ic_notification_star);
        // The watch has only the queue it was given.
        if (!card.onWatch()) state.addCustomAction(Controls.SHUFFLE, "Shuffle", card.shuffled() ? R.drawable.ic_auto_shuffle_on : R.drawable.ic_notification_shuffle_off)
            .addCustomAction(Controls.REPEAT, "Repeat", card.repeatsSong() ? R.drawable.ic_car_repeat_one : card.repeats() ? R.drawable.ic_car_repeat_on : R.drawable.ic_car_repeat)
            .addCustomAction(Controls.RADIO, "Start radio", R.drawable.ic_car_radio);
        session.setPlaybackState(state
            .setState(!card.playing() ? PlaybackState.STATE_PAUSED : card.loading() ? PlaybackState.STATE_BUFFERING : PlaybackState.STATE_PLAYING,
                card.live() ? PlaybackState.PLAYBACK_POSITION_UNKNOWN : card.position, card.speed()).build());
    }

    /** The queue, for a car to show and to jump in. */
    private void line(MainActivity.Card card, long now) {
        String about = card.title + card.bits;
        // It costs a little, and what is added at its end can wait.
        if (about.equals(lineOf) && now - lined < 5000) return;
        lineOf = about;
        lined = now;
        byte[] raw = MainActivity.queue();
        String text = raw == null ? "" : new String(raw, java.nio.charset.StandardCharsets.UTF_8);
        if (text.equals(line)) return;
        line = text;
        String[] rows = text.split("\n", -1);
        place = text.isEmpty() ? -1 : Long.parseLong(rows[0]);
        java.util.List<MediaSession.QueueItem> all = new java.util.ArrayList<>();
        for (int i = 1; i < rows.length; i++) {
            String[] x = rows[i].split("\t", -1);
            if (x.length == 3) all.add(new MediaSession.QueueItem(new android.media.MediaDescription.Builder().setMediaId(x[0]).setTitle(x[1]).setSubtitle(x[2]).build(), Long.parseLong(x[0])));
        }
        session.setQueue(all);
        // So that the place in it is told as well.
        toldBits = -1;
    }

    /** At most 640 pixels a side: it crosses to another process. */
    private static Bitmap shrunk(byte[] cover) {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(cover, 0, cover.length, o);
        o.inJustDecodeBounds = false;
        o.inSampleSize = 1;
        while (Math.max(o.outWidth, o.outHeight) / o.inSampleSize > 640) o.inSampleSize *= 2;
        return BitmapFactory.decodeByteArray(cover, 0, cover.length, o);
    }

    private void foreground(Notification n) {
        if (Build.VERSION.SDK_INT >= 29) startForeground(ID, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK);
        else startForeground(ID, n);
    }

    private PendingIntent open() {
        return PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE);
    }

    private Notification.Action button(int icon, String label, int order) {
        Intent i = new Intent(this, PlaybackService.class).setAction(Integer.toString(order));
        return new Notification.Action.Builder(Icon.createWithResource(this, icon), label,
            PendingIntent.getService(this, order, i, PendingIntent.FLAG_IMMUTABLE)).build();
    }

    private Notification notification(MainActivity.Card card) {
        boolean playing = card != null && card.playing();
        return new Notification.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.ic_media_play)
            .setContentTitle(card == null ? "BitChord" : card.title)
            .setContentText(card == null ? "" : card.artist)
            .setLargeIcon(art)
            .setContentIntent(open())
            .setVisibility(Notification.VISIBILITY_PUBLIC)
            .setOngoing(playing)
            .setShowWhen(false)
            .addAction(button(android.R.drawable.ic_media_previous, "Previous", MainActivity.BACK))
            .addAction(playing ? button(android.R.drawable.ic_media_pause, "Pause", MainActivity.PAUSE) : button(android.R.drawable.ic_media_play, "Play", MainActivity.PLAY))
            .addAction(button(android.R.drawable.ic_media_next, "Next", MainActivity.NEXT))
            .setStyle(new Notification.MediaStyle().setMediaSession(session.getSessionToken()).setShowActionsInCompactView(0, 1, 2))
            .build();
    }
}
