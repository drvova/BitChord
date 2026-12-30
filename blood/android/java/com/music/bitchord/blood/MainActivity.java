package com.music.bitchord.blood;

import android.app.NativeActivity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.View;

/**
 * The app's window. Everything in it is Blood's; this is here because a window that is out of sight
 * gets no frames, and the music has to go on: then it calls the app a few times a second instead.
 */
public final class MainActivity extends NativeActivity {
    // `Order` in app/phone.blood.
    static final int NONE = 0, PLAY = 1, PAUSE = 2, NEXT = 3, BACK = 4, SEEK = 5, HUSH = 6, SHUFFLE = 7, REPEAT = 8, JUMP = 9, METERED = 10, LIKE = 11, RADIO = 12;

    // In bridge.c. All of them belong on the main thread, like everything in the app.
    static native void beat(int order, double value);
    static native byte[] card();
    static native byte[] queue();
    static native byte[] picture();
    static native void poke();
    /** See Wrist. */
    static native byte[] watch(byte[] news);
    static native byte[] source(long id);
    static native byte[] cover(int at);
    /** See CarService and CarCover. */
    static native byte[] car(byte[] ask);
    static native byte[] carCover(byte[] key);
    /** See DownloadService. */
    static native byte[] work(int news);
    /** See Discord. */
    static native byte[] discord(int news, long now);
    // In dac.h, for the DAC's own thread: the song's next frames, and that they get nowhere now.
    static native void pull(java.nio.ByteBuffer into, int frames, int bits);
    static native void lost();
    // These are for the thread of a `Film`: see audio/film.h.
    static native int filmWanted(int id);
    /** The clip's next piece, with where in the song it begins, in milliseconds. Null while there is none. */
    static native String clipNext(int id, long[] from);
    /** Waits until the song is there: 1 to show the picture, 0 to leave it out, -1 when the film is over. */
    static native int clipWhen(int id, long at);
    static native void filmEnd(int id, boolean lost);
    static native boolean filmPicture(int id, java.nio.ByteBuffer y, java.nio.ByteBuffer u, java.nio.ByteBuffer v, int[] shape, long next);

    /** Blood can't draw on this device: see vulkan_check.h. */
    static native boolean blind();

    /** The one that is open, if any. */
    static MainActivity on;

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable look = this::look;
    private boolean away, unfit;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        if (unfit = blind()) {
            startActivity(new Intent(this, Unfit.class));
            finish();
            return;
        }
        on = this;
        Wrist.open(this);
        Watch.open(this);
        Arrival.take(this, getIntent());
        // The app itself opens with its window, a moment later.
        handler.postDelayed(CarService::changed, 1500);
    }

    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        if (!unfit) Arrival.take(this, intent);
    }

    @Override protected void onResume() {
        away = false;
        super.onResume();
        DownloadService.back(this);
        look();
    }

    @Override protected void onPause() {
        super.onPause();
        away = true;
        // For a moment Android still lets a service start.
        look(true);
    }

    @Override protected void onDestroy() {
        // Nothing was opened.
        if (unfit) { super.onDestroy(); return; }
        handler.removeCallbacks(look);
        Wrist.close(this);
        if (on == this) on = null;
        CarService.changed();
        stopService(new Intent(this, PlaybackService.class));
        stopService(new Intent(this, DownloadService.class));
        Discord.close();
        Watch.show(this, null);
        Widget.show(this, null, null);
        super.onDestroy();
    }

    /** The line to a Chromecast at `ip`, four bytes in a number. Called from chromecast.h. */
    static CastLine castLine(int ip, int port) throws Exception { return new CastLine(ip, port); }

    /** Black signs in the system's bars over a white page, and white ones over a dark one. Called from bridge.c. */
    @SuppressWarnings("deprecation") // What replaced it needs Android 11.
    void bars(boolean light) {
        runOnUiThread(() -> {
            int both = View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
            View root = getWindow().getDecorView();
            int now = root.getSystemUiVisibility();
            root.setSystemUiVisibility(light ? now | both : now & ~both);
        });
    }

    /** Keeps a picture or a film among the photos, or lets the listener choose who gets it. Called from bridge.c. */
    boolean hand(String path, boolean keep) { return Hand.give(this, path, keep); }

    /** Shows the system's files, and takes the chosen one like one that another app opens with this one. Called from bridge.c. */
    @SuppressWarnings("deprecation") // What replaced it belongs to a library.
    boolean choose() {
        try {
            // Any kind: most apps don't know what a playlist is, and call it plain bytes.
            startActivityForResult(new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*"), CHOSEN);
            return true;
        } catch (RuntimeException e) { // A television often has no app for files.
            return false;
        }
    }
    private static final int CHOSEN = 7;
    @Override protected void onActivityResult(int which, int how, Intent what) {
        super.onActivityResult(which, how, what);
        if (which == CHOSEN && how == RESULT_OK && what != null && what.getData() != null) Arrival.chosen(this, what.getData());
    }

    /** Called from bridge.c. */
    void buzz(int how) { Buzz.play(this, how); }

    /** For dac.h, on Android 14 and later. */
    byte[] dac() {
        String name = Dac.name(this);
        return name == null ? null : name.getBytes(java.nio.charset.StandardCharsets.UTF_8);
    }
    long openDac(int rate, int bits) { return Dac.open(this, rate, bits); }
    void closeDac() { Dac.close(); }

    /** Back leaves the app as Home does: closing it would end the music. */
    @Override public void onBackPressed() {
        if (!moveTaskToBack(true)) super.onBackPressed();
    }

    /** Carries out an order from the notification, a headset, the watch or the system. */
    void order(int order, double value) {
        beat(order, value);
        // On screen but asleep, the window needs a nudge to show it.
        if (!away && hasWindowFocus()) poke();
        look();
    }

    /** Goes on with what a car waits for, on the screen or off it. */
    void stir() {
        look();
        if (!away && hasWindowFocus()) poke();
    }

    /** The app was told that the network is a metered one. */
    private boolean metered;
    /** And that there is none. */
    private boolean offline;
    /** The app is there to be told: it opens with its window, after `onResume`. */
    private boolean hears;

    private void meter() {
        if (!hears && !(hears = work(DownloadService.ASK) != null)) return;
        android.net.ConnectivityManager net = getSystemService(android.net.ConnectivityManager.class);
        boolean now = net != null && net.getActiveNetwork() != null && net.isActiveNetworkMetered();
        boolean none = net != null && net.getActiveNetwork() == null;
        if (none != offline) { offline = none; work(none ? DownloadService.OFFLINE : DownloadService.ONLINE); }
        // What there is without one says nothing.
        if (now == metered || none) return;
        metered = now;
        beat(METERED, now ? 1 : 0);
    }

    private void look() { look(false); }
    private void look(boolean leaving) {
        handler.removeCallbacks(look);
        meter();
        if (away) beat(NONE, 0);
        if (Wrist.turn(this) && !away && hasWindowFocus()) poke();
        Card card = Card.read();
        PlaybackService service = PlaybackService.on;
        if (service != null) service.show(card);
        else if (card != null && (card.playing() || card.onWatch())) PlaybackService.start(this);
        Watch.show(this, card);
        Widget.show(this, card, service == null ? null : service.cover(card));
        Discord.look(this);
        boolean saving = DownloadService.look(this, away, leaving);
        if (!away) handler.postDelayed(look, 500);
        // With nothing playing for long the service stops, and then this does.
        else if (service != null || PlaybackService.starting) handler.postDelayed(look, (card != null && card.playing()) || saving ? 250 : 1000);
        else if (saving || DownloadService.waits()) handler.postDelayed(look, saving ? 250 : 1000);
        else DownloadService.left(this);
    }

    /** Called from bridge.c: "7 /path" rolls that file as film 7. */
    static void film(String text) {
        int space = text.indexOf(' ');
        new Film(Integer.parseUnsignedInt(text.substring(0, space)), text.substring(space + 1)).start();
    }

    /** A button of a widget, the tile or the watch, by its name. False when nothing is open that it could be for. */
    static boolean press(String button) {
        Card card = on == null ? null : Card.read();
        if (card == null) return false;
        switch (button) {
            case "toggle":
                on.order(card.playing() ? PAUSE : PLAY, 0);
                // Android may refuse the service from here, and without it the music would stop at some point by itself.
                if (!card.playing() && on.stranded()) on.order(PAUSE, 0);
                break;
            case "next": on.order(NEXT, 0); break;
            case "previous": on.order(BACK, 0); break;
            case "shuffle": on.order(SHUFFLE, 0); break;
            case "like": on.order(LIKE, 0); break;
            case "repeat": on.order(REPEAT, 0); break;
            default: return false;
        }
        return true;
    }

    /** Out of sight, and without the service that keeps the music going. */
    boolean stranded() { return away && PlaybackService.on == null && !PlaybackService.starting; }

    /** What is playing: `Phone.card`. */
    static final class Card {
        String title, artist;
        long position, duration;
        int bits;

        boolean playing() { return (bits & 1) != 0; }
        boolean loading() { return (bits & 2) != 0; }
        boolean live() { return (bits & 4) != 0; }
        boolean shuffled() { return (bits & 8) != 0; }
        boolean repeats() { return (bits & 16) != 0; }
        boolean repeatsSong() { return (bits & 32) != 0; }
        /** How many seconds of it go by in one. */
        float speed() { int n = bits >> 8 & 255; return n == 0 ? 1f : n / 100f; }
        /** The watch plays it, and the phone is silent. */
        boolean onWatch() { return (bits & 65536) != 0; }
        /** The switches for the lock screen: 0 has the player there, 1 while paused too, 2 a large clock, 3 its two round buttons, 4 keeps the screen on. */
        boolean lock(int which) { return (bits >> 17 + which & 1) != 0; }
        boolean liked() { return (bits & 128) != 0; }
        boolean hasNext() { return (bits & 64) != 0; }

        static Card read() { return parse(card()); }

        static Card parse(byte[] raw) {
            if (raw == null) return null;
            String[] lines = new String(raw, java.nio.charset.StandardCharsets.UTF_8).split("\n", -1);
            if (lines.length != 5) return null;
            Card c = new Card();
            c.title = lines[0];
            c.artist = lines[1];
            c.position = Long.parseLong(lines[2]) * 1000;
            c.duration = Long.parseLong(lines[3]) * 1000;
            c.bits = Integer.parseInt(lines[4]);
            return c;
        }
    }
}
