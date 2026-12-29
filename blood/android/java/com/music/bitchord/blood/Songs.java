package com.music.bitchord.blood;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import com.google.android.gms.tasks.Tasks;
import com.google.android.gms.wearable.ChannelClient;
import com.google.android.gms.wearable.Wearable;
import java.io.BufferedOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.io.RandomAccessFile;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;

/**
 * Gives the watch the bytes of the songs it plays, as `PATH_STREAM` in WearProtocol.kt has it. Each read is a channel of
 * its own, and a seek there closes one and opens another, so that one ends early is nothing special.
 */
final class Songs {
    private static final ExecutorService POOL = Executors.newCachedThreadPool();
    private static final int PIECE = 32 * 1024;
    /** How long to wait for a song's first bytes, and for the next ones, in milliseconds. */
    static long comes = 45_000, goesOn = 30_000;

    private Songs() {}

    /** Says where a song's bytes are: `State.bytes_of`. */
    interface Finder { String find(long id) throws Exception; }

    static void serve(Context app, ChannelClient.Channel channel) {
        POOL.execute(() -> {
            ChannelClient client = Wearable.getChannelClient(app);
            try (InputStream in = Tasks.await(client.getInputStream(channel), 10, TimeUnit.SECONDS);
                 OutputStream out = Tasks.await(client.getOutputStream(channel), 10, TimeUnit.SECONDS)) {
                pour(in, out, Songs::ask);
            } catch (Exception e) {
                Log.d("BitChord", "a read of the watch's ended: " + e);
            } finally {
                client.close(channel);
            }
        });
    }

    /** The app is only to be asked on the main thread. */
    private static String ask(long id) throws Exception {
        FutureTask<byte[]> asked = new FutureTask<>(() -> MainActivity.on == null ? null : MainActivity.source(id));
        new Handler(Looper.getMainLooper()).post(asked);
        byte[] raw = asked.get(5, TimeUnit.SECONDS);
        return raw == null ? "" : new String(raw, StandardCharsets.UTF_8);
    }

    /** Answers one read. The file may still be growing towards the size that was said. */
    static void pour(InputStream in, OutputStream to, Finder finder) throws Exception {
        DataInputStream asks = new DataInputStream(in);
        DataOutputStream out = new DataOutputStream(new BufferedOutputStream(to, PIECE));
        long id = number(asks.readUTF()), at = asks.readLong(), length = asks.readLong();
        String place = finder.find(id);
        for (long since = System.nanoTime(); place.equals("wait") && past(since) < comes; place = finder.find(id)) Thread.sleep(150);
        int cut = place.indexOf('\t');
        long size = cut < 0 ? -1 : Long.parseLong(place.substring(0, cut));
        if (at < 0 || at > size) {
            out.writeByte(1);
            out.writeLong(-1);
            out.flush();
            return;
        }
        long left = length < 0 ? size - at : Math.min(length, size - at);
        try (RandomAccessFile file = new RandomAccessFile(place.substring(cut + 1), "r")) {
            out.writeByte(0);
            out.writeLong(left);
            byte[] piece = new byte[PIECE];
            long since = System.nanoTime();
            for (int waits = 0; left > 0; ) {
                file.seek(at);
                int n = file.read(piece, 0, (int) Math.min(piece.length, left));
                if (n > 0) {
                    out.write(piece, 0, n);
                    at += n;
                    left -= n;
                    since = System.nanoTime();
                    continue;
                }
                out.flush();
                // Whether more is coming at all.
                if (past(since) > goesOn || ++waits % 8 == 0 && finder.find(id).isEmpty()) throw new IOException("the rest doesn't come");
                Thread.sleep(100);
            }
            out.flush();
        }
    }
    private static long past(long since) { return (System.nanoTime() - since) / 1_000_000; }

    /** Of bitchord://song/12.flac the 12, or 0, which no song has. */
    static long number(String uri) {
        if (!uri.startsWith("bitchord://song/")) return 0;
        String end = uri.substring(16);
        int dot = end.indexOf('.');
        try { return Long.parseLong(dot < 0 ? end : end.substring(0, dot)); } catch (NumberFormatException e) { return 0; }
    }
}
