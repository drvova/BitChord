package com.music.bitchord.blood;

import android.app.Activity;
import android.content.ClipData;
import android.content.ContentProvider;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.os.ParcelFileDescriptor;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.io.OutputStream;
import java.nio.file.Files;

/** A picture or a film that leaves the app: into the photos, or to the app the listener chooses, which reads it from here. */
public final class Hand extends ContentProvider {
    static final String NAME = "com.music.bitchord.blood.shared";

    static boolean give(Activity from, String path, boolean keep) {
        if (path.startsWith("https://") || path.startsWith("bitchord://")) return link(from, path);
        File file = new File(path);
        if (!file.isFile()) return false;
        try {
            return keep ? keep(from, file) : share(from, file);
        } catch (IOException | RuntimeException e) { // A full disk, or a phone without an app to share with.
            return false;
        }
    }

    static String kind(String name) { return name.endsWith(".mp4") ? "video/mp4" : name.endsWith(".png") ? "image/png" : name.endsWith(".csv") ? "text/csv" : name.endsWith(".m3u8") ? "audio/x-mpegurl" : name.endsWith(".xspf") ? "application/xspf+xml"
                : name.endsWith(".jspf") ? "application/json" : name.endsWith(".xml") ? "text/xml" : "application/octet-stream"; }

    /** Before Android 10 this needs the permission for everything there is, which the app doesn't ask for. */
    private static boolean keep(Context c, File file) throws IOException {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return false;
        boolean film = kind(file.getName()).startsWith("video/");
        ContentResolver all = c.getContentResolver();
        ContentValues about = new ContentValues();
        about.put(MediaStore.MediaColumns.DISPLAY_NAME, file.getName());
        about.put(MediaStore.MediaColumns.MIME_TYPE, kind(file.getName()));
        about.put(MediaStore.MediaColumns.RELATIVE_PATH, (film ? Environment.DIRECTORY_MOVIES : Environment.DIRECTORY_PICTURES) + "/BitChord");
        about.put(MediaStore.MediaColumns.IS_PENDING, 1);
        Uri to = all.insert(film ? MediaStore.Video.Media.EXTERNAL_CONTENT_URI : MediaStore.Images.Media.EXTERNAL_CONTENT_URI, about);
        if (to == null) return false;
        try (OutputStream out = all.openOutputStream(to)) {
            if (out == null) throw new IOException();
            Files.copy(file.toPath(), out);
        } catch (IOException e) {
            all.delete(to, null, null);
            throw e;
        }
        about.clear();
        about.put(MediaStore.MediaColumns.IS_PENDING, 0);
        return all.update(to, about, null, null) == 1;
    }

    private static boolean link(Activity from, String url) {
        try {
            from.startActivity(Intent.createChooser(new Intent(Intent.ACTION_SEND).setType("text/plain").putExtra(Intent.EXTRA_TEXT, url), null));
            return true;
        } catch (RuntimeException e) { // A television has nothing to share with.
            return false;
        }
    }

    private static boolean share(Activity from, File file) {
        Uri at = new Uri.Builder().scheme("content").authority(NAME).appendPath(file.getName()).build();
        Intent send = new Intent(Intent.ACTION_SEND).setType(kind(file.getName())).putExtra(Intent.EXTRA_STREAM, at)
                .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
        send.setClipData(ClipData.newRawUri(null, at));
        from.startActivity(Intent.createChooser(send, null));
        return true;
    }

    /** Only what lies in the one folder that the app puts these in. */
    private File file(Uri uri) throws FileNotFoundException {
        String name = uri.getLastPathSegment();
        Context c = getContext();
        if (c == null || name == null || uri.getPathSegments().size() != 1 || name.contains("/") || name.startsWith(".")) throw new FileNotFoundException();
        File file = new File(new File(c.getFilesDir(), "shared"), name);
        if (!file.isFile()) throw new FileNotFoundException();
        return file;
    }

    @Override
    public boolean onCreate() { return true; }

    @Override
    public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        if (!"r".equals(mode)) throw new FileNotFoundException();
        return ParcelFileDescriptor.open(file(uri), ParcelFileDescriptor.MODE_READ_ONLY);
    }

    @Override
    public String getType(Uri uri) { return uri.getLastPathSegment() == null ? null : kind(uri.getLastPathSegment()); }

    @Override
    public Cursor query(Uri uri, String[] columns, String where, String[] with, String order) {
        try {
            File file = file(uri);
            MatrixCursor out = new MatrixCursor(new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE});
            out.addRow(new Object[] {file.getName(), file.length()});
            return out;
        } catch (FileNotFoundException e) {
            return null;
        }
    }

    @Override
    public Uri insert(Uri uri, ContentValues values) { return null; }

    @Override
    public int delete(Uri uri, String where, String[] with) { return 0; }

    @Override
    public int update(Uri uri, ContentValues values, String where, String[] with) { return 0; }
}
