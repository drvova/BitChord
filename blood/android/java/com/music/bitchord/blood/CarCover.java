package com.music.bitchord.blood;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelFileDescriptor;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.UUID;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.Semaphore;
import java.util.concurrent.TimeUnit;

/**
 * The covers of a car's rows. The car reads them by itself, from any of its processes, so this is open to every app; but a
 * cover has a name nobody can guess, which only the car was told.
 */
public final class CarCover extends ContentProvider {
    static final String NAME = "com.music.bitchord.blood.car";
    private static final int MOST = 3000, SIDE = 320;
    private static final long PATIENCE = 10_000;

    /** What each name stands for, for `Phone.car_cover`, the oldest first, and the other way round. */
    private static final Map<String, String> keys = new LinkedHashMap<>(), names = new LinkedHashMap<>();
    private final Semaphore few = new Semaphore(4);
    private final Handler handler = new Handler(Looper.getMainLooper());
    private boolean swept;

    static Uri uri(String key) {
        synchronized (keys) {
            String name = names.get(key);
            if (name == null) {
                name = UUID.randomUUID().toString();
                if (keys.size() >= MOST) { String old = keys.keySet().iterator().next(); names.remove(keys.remove(old)); }
                keys.put(name, key);
                names.put(key, name);
            }
            return new Uri.Builder().scheme("content").authority(NAME).appendPath(name).build();
        }
    }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        String name = uri.getLastPathSegment(), key;
        synchronized (keys) { key = name == null ? null : keys.get(name); }
        Context c = getContext();
        if (!"r".equals(mode) || key == null || c == null || uri.getPathSegments().size() != 1) throw new FileNotFoundException();
        try {
            return ParcelFileDescriptor.open(file(c, name, key), ParcelFileDescriptor.MODE_READ_ONLY);
        } catch (IOException e) {
            throw new FileNotFoundException();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new FileNotFoundException();
        }
    }

    private File file(Context c, String name, String key) throws IOException, InterruptedException {
        File folder = new File(c.getCacheDir(), "car");
        synchronized (this) {
            // The names are new ones each time the app starts.
            if (!swept) { File[] old = folder.listFiles(); if (old != null) for (File x : old) x.delete(); }
            swept = true;
        }
        File at = new File(folder, name);
        if (at.isFile()) return at;
        if (!few.tryAcquire(PATIENCE, TimeUnit.MILLISECONDS)) throw new IOException();
        try {
            byte[] cover = fetch(key);
            BitmapFactory.Options o = new BitmapFactory.Options();
            o.inJustDecodeBounds = true;
            BitmapFactory.decodeByteArray(cover, 1, cover.length - 1, o);
            o.inJustDecodeBounds = false;
            o.inSampleSize = 1;
            while (Math.min(o.outWidth, o.outHeight) / (o.inSampleSize * 2) >= SIDE) o.inSampleSize *= 2;
            Bitmap picture = BitmapFactory.decodeByteArray(cover, 1, cover.length - 1, o);
            if (picture == null) throw new IOException();
            Files.createDirectories(folder.toPath());
            File part = File.createTempFile("part", null, folder);
            try (OutputStream out = Files.newOutputStream(part.toPath())) { picture.compress(Bitmap.CompressFormat.JPEG, 88, out); }
            if (!part.renameTo(at)) throw new IOException();
            return at;
        } finally {
            few.release();
        }
    }

    /** A byte and the picture. The app is only to be asked on its own thread, a few times until the picture is here. */
    private byte[] fetch(String key) throws IOException, InterruptedException {
        long until = android.os.SystemClock.elapsedRealtime() + PATIENCE;
        byte[] ask = key.getBytes(StandardCharsets.UTF_8);
        while (android.os.SystemClock.elapsedRealtime() < until) {
            CompletableFuture<byte[]> got = new CompletableFuture<>();
            handler.post(() -> got.complete(MainActivity.on == null ? null : MainActivity.carCover(ask)));
            byte[] cover;
            try {
                cover = got.get(PATIENCE, TimeUnit.MILLISECONDS);
            } catch (java.util.concurrent.ExecutionException | java.util.concurrent.TimeoutException e) {
                throw new IOException(e);
            }
            if (cover == null || cover.length == 0 || cover[0] == 1) throw new IOException();
            if (cover[0] == 2) return cover;
            Thread.sleep(150);
        }
        throw new IOException();
    }

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri uri) { return "image/jpeg"; }
    @Override public Cursor query(Uri uri, String[] columns, String where, String[] with, String order) { return null; }
    @Override public Uri insert(Uri uri, ContentValues values) { return null; }
    @Override public int delete(Uri uri, String where, String[] with) { return 0; }
    @Override public int update(Uri uri, ContentValues values, String where, String[] with) { return 0; }
}
