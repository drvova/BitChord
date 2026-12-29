package com.music.bitchord.blood;

import android.graphics.Bitmap;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import com.google.android.gms.wearable.Asset;
import com.google.android.gms.wearable.DataMap;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.LinkedHashMap;
import java.util.Map;

/** Puts covers on the first rows of the watch's queue. Those take a while, so the queue goes out without the last ones and then again. */
final class Rows implements Runnable {
    /** As in the Kotlin app: how many rows get one, and its side in pixels. */
    private static final int MOST = 12, SIDE = 96;
    /** How long the watch waits for the queue at most, and how long the last covers may take, in milliseconds. */
    private static final long SOON = 700, LATEST = 8000;
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    /** The small covers made last, by song. An empty one is a song without. */
    private static final Map<String, byte[]> KNOWN = new LinkedHashMap<String, byte[]>(16, 0.75f, true) {
        @Override protected boolean removeEldestEntry(Map.Entry<String, byte[]> e) { return size() > 48; }
    };
    private static Rows last;

    private final ArrayList<DataMap> rows;
    private final Runnable send;
    private final long since = SystemClock.elapsedRealtime();
    private boolean sent, more;

    Rows(ArrayList<DataMap> rows, Runnable send) { this.rows = rows; this.send = send; }

    void go() { last = this; run(); }

    @Override public void run() {
        // The watch has asked again.
        if (last != this) return;
        boolean waiting = false, painted = false;
        for (int i = 0; i < Math.min(rows.size(), MOST) && !painted; i++) {
            DataMap row = rows.get(i);
            if (row.containsKey("art")) continue;
            String song = row.getString("title") + "\n" + row.getString("artist");
            byte[] small = KNOWN.get(song);
            if (small == null) {
                byte[] got = MainActivity.on == null ? null : MainActivity.cover(row.getInt("index"));
                if (got != null && got.length > 0 && got[0] == 0) { waiting = true; continue; }
                Bitmap b = got == null || got.length < 2 ? null : Watch.square(Arrays.copyOfRange(got, 1, got.length), SIDE);
                small = b == null ? new byte[0] : Watch.jpeg(b, 80);
                KNOWN.put(song, small);
                // The app draws in between.
                painted = b != null;
            }
            if (small.length > 0) { row.putAsset("art", Asset.createFromBytes(small)); more = true; }
        }
        long past = SystemClock.elapsedRealtime() - since;
        boolean over = !waiting && !painted || past > LATEST;
        if (sent ? over && more : over || past > SOON) { sent = true; more = false; send.run(); }
        if (!over) MAIN.postDelayed(this, painted ? 1 : 100);
    }
}
