package com.music.bitchord.blood;

import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;

/** What another app opens or shares with this one: a link, or a song. core/links.blood finds out what is in it. */
final class Arrival {
    /** Another one came since. */
    private static int turn;

    private Arrival() {}

    /** Takes what is in `intent`, which then has nothing in it: Android gives the same one again to a window that comes back. */
    static void take(Context c, Intent intent) {
        if (intent == null || intent.getAction() == null || (intent.getFlags() & Intent.FLAG_ACTIVITY_LAUNCHED_FROM_HISTORY) != 0) return;
        String action = intent.getAction();
        Uri at = intent.getData();
        CharSequence said = action.equals(Intent.ACTION_SEND) ? intent.getCharSequenceExtra(Intent.EXTRA_TEXT) : null;
        String play = action.equals(android.provider.MediaStore.INTENT_ACTION_MEDIA_PLAY_FROM_SEARCH) ? String.valueOf(intent.getStringExtra(android.app.SearchManager.QUERY)) : null;
        intent.setAction(Intent.ACTION_MAIN);
        if (play != null) Wrist.hear("say\t" + (play.equals("null") ? "" : play.replaceAll("\\s+", " ")));
        if (said != null) open(said.toString());
        if (!action.equals(Intent.ACTION_VIEW) || at == null || at.getScheme() == null) return;
        switch (at.getScheme()) {
            case "http": case "https": case "bitchord": open(at.toString()); break;
            // Not file:, with which any app could name one of this app's own.
            case ContentResolver.SCHEME_CONTENT: if (!Hand.NAME.equals(at.getAuthority())) fetch(c.getApplicationContext(), at, intent.getType()); break;
            default:
        }
    }

    /** What the listener chose in the system's files. */
    static void chosen(Context c, Uri at) {
        if (ContentResolver.SCHEME_CONTENT.equals(at.getScheme()) && !Hand.NAME.equals(at.getAuthority())) fetch(c.getApplicationContext(), at, c.getContentResolver().getType(at));
    }

    private static void open(String text) {
        turn++;
        Wrist.hear("open\t" + text.replaceAll("\\s+", " "));
    }

    /** Leave to read it ends with this window, and a song is read for as long as it plays: so it is copied, in place of the last one. */
    private static void fetch(Context c, Uri at, String type) {
        int mine = ++turn;
        android.os.Handler main = new android.os.Handler(android.os.Looper.getMainLooper());
        new Thread(() -> {
            File to = null;
            try (InputStream in = c.getContentResolver().openInputStream(at)) {
                File dir = new File(c.getFilesDir(), "opened/" + System.nanoTime());
                if (in != null && dir.mkdirs()) { to = new File(dir, name(c, at, type)); Files.copy(in, to.toPath(), StandardCopyOption.REPLACE_EXISTING); }
            } catch (IOException | RuntimeException e) { // A full disk, or a song that its app keeps to itself after all.
                if (to != null) to.delete();
                to = null;
            }
            File got = to;
            main.post(() -> {
                if (mine != turn) { if (got != null) clear(got.getParentFile()); return; }
                File[] all = new File(c.getFilesDir(), "opened").listFiles();
                if (all != null) for (File f : all) if (got == null || !f.equals(got.getParentFile())) clear(f);
                Wrist.hear("open\t" + (got == null ? "" : got.getPath()));
            });
        }).start();
    }
    private static void clear(File dir) {
        File[] all = dir.listFiles();
        if (all != null) for (File f : all) f.delete();
        dir.delete();
    }

    /** What the other app calls it, with an ending that says what it is. */
    static String name(Context c, Uri at, String type) {
        String name = null;
        try (Cursor row = c.getContentResolver().query(at, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (row != null && row.moveToFirst()) name = row.getString(0);
        } catch (RuntimeException e) { /* Its address has a name too. */ }
        if (name == null) name = at.getLastPathSegment();
        if (name == null) name = "Song";
        name = name.substring(name.lastIndexOf('/') + 1).replaceAll("[\\p{Cntrl}\\\\]", " ").trim();
        while (name.startsWith(".")) name = name.substring(1);
        // A file's name has 255 bytes at most.
        int dot = name.lastIndexOf('.');
        String end = dot > 0 && name.length() - dot <= 6 ? name.substring(dot) : ending(type);
        String front = dot > 0 && name.length() - dot <= 6 ? name.substring(0, dot) : name;
        if (front.length() > 60) front = front.substring(0, Character.isHighSurrogate(front.charAt(59)) ? 59 : 60);
        return (front.isEmpty() ? "Song" : front) + end;
    }
    private static String ending(String type) {
        switch (type == null ? "" : type) {
            case "audio/flac": case "audio/x-flac": case "application/x-flac": return ".flac";
            case "audio/ogg": case "application/ogg": case "application/x-ogg": return ".ogg";
            case "audio/opus": return ".opus";
            case "audio/mp4": case "audio/x-m4a": case "audio/m4a": case "audio/aac": return ".m4a";
            case "audio/wav": case "audio/x-wav": return ".wav";
            case "audio/webm": return ".webm";
            case "audio/x-dsf": case "audio/dsf": case "audio/dsd": return ".dsf";
            case "text/csv": case "text/comma-separated-values": case "text/tab-separated-values": return ".csv";
            case "audio/mpegurl": case "audio/x-mpegurl": case "application/x-mpegurl": case "application/vnd.apple.mpegurl": return ".m3u";
            case "application/xspf+xml": return ".xspf";
            case "application/json": case "application/jspf+json": return ".json";
            case "text/xml": case "application/xml": return ".xml";
            case "audio/x-dff": case "audio/dff": return ".dff";
            default: return ".mp3";
        }
    }
}
