package com.music.bitchord.blood;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Color;
import android.media.AudioManager;
import android.os.SystemClock;
import android.util.Log;
import com.google.android.gms.wearable.Asset;
import com.google.android.gms.wearable.CapabilityClient;
import com.google.android.gms.wearable.CapabilityInfo;
import com.google.android.gms.wearable.DataMap;
import com.google.android.gms.wearable.PutDataMapRequest;
import com.google.android.gms.wearable.Wearable;
import java.io.ByteArrayOutputStream;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;

/**
 * The watch's side of the app: tells it what is playing and does what it asks. The watch app is the
 * Kotlin one, in wearos/, and WearProtocol.kt there says what the names below mean. Main thread only.
 */
final class Watch {
    private static final String ROOT = "/bitchord/", WATCH = "bitchord_watch";
    private static final int ART = 240;

    private static boolean listening, near;
    /** What the watch was last told, and where the song was then. */
    private static String said = "";
    private static long told, toldAt;
    /** The cover of the song `artOf`, ready to send. */
    private static String artOf = "";
    private static byte[] art;
    private static ArrayList<Integer> colors;
    private static int looks;

    private Watch() {}

    /** Has the watch, if there is one, noticed when it comes and goes. */
    static void open(Context c) {
        if (listening) return;
        listening = true;
        Context app = c.getApplicationContext();
        try {
            CapabilityClient who = Wearable.getCapabilityClient(app);
            // A phone without Play services, or without a watch app of its own, answers with a failure: no watch.
            who.addListener(info -> seen(app, info), WATCH).addOnFailureListener(e -> { });
            who.getCapability(WATCH, CapabilityClient.FILTER_REACHABLE).addOnSuccessListener(info -> seen(app, info));
        } catch (RuntimeException e) {
            Log.w("BitChord", "no watch", e);
        }
    }

    private static void seen(Context app, CapabilityInfo info) { Wrist.seen(info.getNodes()); near(app, !info.getNodes().isEmpty()); }

    static void near(Context app, boolean is) {
        if (is && !near) { near = true; said = ""; show(app, MainActivity.on == null ? null : MainActivity.Card.read()); }
        near = is;
    }

    /** Tells the watch what has changed, if anything has. Called several times a second. */
    static void show(Context c, MainActivity.Card card) {
        if (!near) return;
        AudioManager audio = c.getSystemService(AudioManager.class);
        int volume = audio.getStreamVolume(AudioManager.STREAM_MUSIC), most = audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC);
        boolean there = card != null && card.onWatch();
        // Its own is what its crown turns, when it is what plays.
        if (there && Wrist.most > 0) { volume = Wrist.level; most = Wrist.most; }
        long now = SystemClock.elapsedRealtime();
        String song = "", text = volume + "/" + most;
        boolean runs = card != null && card.playing() && !card.loading();
        if (card != null) {
            song = card.title + "\n" + card.artist + "\n" + card.duration;
            if (!song.equals(artOf)) { artOf = song; art = null; colors = null; looks = 0; }
            // From the network it takes a moment, and some songs have none.
            if (art == null && looks < 40) { looks++; paint(MainActivity.picture()); }
            text += "\n" + song + "\n" + card.bits + "\n" + (art != null);
        }
        long expected = told + (runs ? (long) ((now - toldAt) * card.speed()) : 0);
        if (text.equals(said) && (card == null || card.live() || Math.abs(card.position - expected) < 1500)) return;
        said = text;
        told = card == null ? 0 : card.position;
        toldAt = now;

        PutDataMapRequest r = PutDataMapRequest.create(ROOT + "now_playing");
        DataMap m = r.getDataMap();
        m.putBoolean("has_track", card != null);
        // Also what makes this differ from what was said before, without which the watch isn't told.
        m.putLong("position_at", System.currentTimeMillis());
        m.putInt("volume", volume);
        m.putInt("volume_max", most);
        m.putBoolean("watch_speaker", there);
        if (card != null) {
            m.putString("media_id", song);
            m.putString("title", card.title);
            m.putString("artist", card.artist);
            m.putBoolean("playing", card.playing());
            m.putBoolean("advancing", runs);
            m.putLong("position_ms", card.position);
            m.putLong("duration_ms", card.live() ? 0 : card.duration);
            m.putFloat("speed", card.speed());
            // Back also returns to the start of the first song.
            m.putBoolean("has_previous", true);
            m.putBoolean("has_next", card.hasNext());
            // A broadcast is nothing to keep.
            m.putBoolean("can_like", !card.live());
            m.putBoolean("liked", card.liked());
            m.putBoolean("shuffle", card.shuffled());
            // Media3's numbers.
            m.putInt("repeat", card.repeatsSong() ? 1 : card.repeats() ? 2 : 0);
            if (art != null) {
                m.putAsset("art", Asset.createFromBytes(art));
                m.putString("art_id", song);
                m.putIntegerArrayList("colors", colors);
            }
        }
        send(c, r);
    }

    /** Does what the watch asks. `what` is the end of the message's path. */
    static void command(Context c, String what, String value) {
        // Whoever asks is there, whatever was heard of it before.
        near = true;
        MainActivity app = MainActivity.on;
        MainActivity.Card card = app == null ? null : MainActivity.Card.read();
        if (what.equals("volume") && card != null && card.onWatch()) {
            int by = (int) number(value, 0);
            if (by != 0) Wrist.volume(c, by > 0 ? "+" + by : "" + by);
        } else if (what.equals("volume")) {
            AudioManager audio = c.getSystemService(AudioManager.class);
            int to = audio.getStreamVolume(AudioManager.STREAM_MUSIC) + (int) number(value, 0);
            try {
                audio.setStreamVolume(AudioManager.STREAM_MUSIC, Math.max(0, Math.min(audio.getStreamMaxVolume(AudioManager.STREAM_MUSIC), to)), 0);
            } catch (SecurityException e) {
                Log.w("BitChord", "the volume is not to be changed now", e);
            }
        } else if (card == null) {
            // Nothing is open here, and a watch can't open it.
            said = "";
        } else switch (what) {
            case "toggle": case "next": case "previous": case "shuffle": case "like": case "repeat": MainActivity.press(what); break;
            case "seek": if (number(value, -1) >= 0) app.order(MainActivity.SEEK, number(value, 0) / 1000.0); break;
            case "skip_to": if (number(value, -1) >= 0) app.order(MainActivity.JUMP, number(value, 0)); break;
            case "queue": queue(c, card); return;
            case "speaker_watch": Wrist.start(c); Wrist.outputs(c); break;
            case "select_output": Wrist.select(c, (int) number(value, 0)); Wrist.outputs(c); break;
            case "outputs": Wrist.outputs(c); return;
            default: said = "";
        }
        show(c, MainActivity.on == null ? null : MainActivity.Card.read());
    }

    private static void queue(Context c, MainActivity.Card card) {
        byte[] raw = MainActivity.queue();
        if (raw == null) return;
        String[] lines = new String(raw, StandardCharsets.UTF_8).split("\n");
        ArrayList<DataMap> rows = new ArrayList<>();
        for (int i = 1; i < lines.length; i++) {
            String[] cells = lines[i].split("\t", -1);
            if (cells.length != 3) continue;
            DataMap row = new DataMap();
            row.putInt("index", (int) number(cells[0], 0));
            row.putString("title", cells[1]);
            row.putString("artist", cells[2]);
            rows.add(row);
        }
        int at = (int) number(lines[0], 0);
        String song = card.title + "\n" + card.artist + "\n" + card.duration;
        new Rows(rows, () -> {
            PutDataMapRequest r = PutDataMapRequest.create(ROOT + "queue");
            DataMap m = r.getDataMap();
            m.putDataMapArrayList("items", rows);
            m.putInt("current_index", at);
            m.putString("queue_media_id", song);
            // Always a change, so asking twice for the same queue still lands.
            m.putLong("position_at", System.currentTimeMillis());
            send(c, r);
        }).go();
    }

    static void send(Context c, PutDataMapRequest r) {
        Wearable.getDataClient(c.getApplicationContext()).putDataItem(r.asPutDataRequest().setUrgent())
            .addOnFailureListener(e -> Log.w("BitChord", "not told the watch", e));
    }

    private static long number(String s, long otherwise) {
        try { return Long.parseLong(s); } catch (NumberFormatException e) { return otherwise; }
    }

    /** Makes the watch's cover, and picks its colours: one from each corner, which is where its background puts them. */
    private static void paint(byte[] cover) {
        Bitmap small = square(cover, ART);
        if (small == null) return;
        art = jpeg(small, 85);
        int half = ART / 2;
        int[] dots = new int[half * half];
        colors = new ArrayList<>();
        for (int corner = 0; corner < 4; corner++) {
            small.getPixels(dots, 0, half, corner % 2 * half, corner / 2 * half, half, half);
            colors.add(blend(dots));
        }
    }

    /** The middle of a cover, `side` pixels across, or null. */
    static Bitmap square(byte[] cover, int side) {
        if (cover == null) return null;
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        BitmapFactory.decodeByteArray(cover, 0, cover.length, o);
        o.inJustDecodeBounds = false;
        o.inSampleSize = 1;
        while (Math.min(o.outWidth, o.outHeight) / o.inSampleSize >= side * 2) o.inSampleSize *= 2;
        Bitmap whole = BitmapFactory.decodeByteArray(cover, 0, cover.length, o);
        if (whole == null) return null;
        int from = Math.min(whole.getWidth(), whole.getHeight());
        Bitmap square = Bitmap.createBitmap(whole, (whole.getWidth() - from) / 2, (whole.getHeight() - from) / 2, from, from);
        return Bitmap.createScaledBitmap(square, side, side, true);
    }
    static byte[] jpeg(Bitmap b, int quality) {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        b.compress(Bitmap.CompressFormat.JPEG, quality, out);
        return out.toByteArray();
    }

    /** The mean, in which a strong colour counts for more than a grey. */
    static int blend(int[] dots) {
        double r = 0, g = 0, b = 0, all = 0;
        for (int d : dots) {
            int x = Color.red(d), y = Color.green(d), z = Color.blue(d);
            double weight = 8 + Math.max(x, Math.max(y, z)) - Math.min(x, Math.min(y, z));
            r += x * weight; g += y * weight; b += z * weight; all += weight;
        }
        return Color.rgb((int) (r / all), (int) (g / all), (int) (b / all));
    }
}
