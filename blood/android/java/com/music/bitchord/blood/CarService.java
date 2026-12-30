package com.music.bitchord.blood;

import android.content.pm.ApplicationInfo;
import android.content.pm.PackageManager;
import android.media.browse.MediaBrowser;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.Process;
import android.support.v4.media.MediaBrowserCompat;
import android.support.v4.media.MediaDescriptionCompat;
import android.support.v4.media.session.MediaSessionCompat;
import androidx.media.MediaBrowserServiceCompat;
import androidx.media.utils.MediaConstants;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/**
 * The music for Android Auto, which draws the lists itself and only asks what is in them. Blood answers (app/car.blood),
 * so the app has to be open; it needn't be on the screen.
 */
public final class CarService extends MediaBrowserServiceCompat {
    static final String CLOSED = "Open BitChord on your phone first";
    private static final long STEP = 250, PATIENCE = 20_000;

    private static CarService on;
    private static final Handler handler = new Handler(Looper.getMainLooper());
    /** Lists that said the app is closed, or that it was open. */
    private final Set<String> shown = new HashSet<>();

    @Override public void onCreate() {
        super.onCreate();
        on = this;
        setSessionToken(MediaSessionCompat.Token.fromToken(Controls.hold(this).getSessionToken()));
    }

    @Override public void onDestroy() {
        on = null;
        Controls.letGo();
        super.onDestroy();
    }

    /** The app was opened, or closed, so the car may ask again. */
    static void changed() {
        if (on == null) return;
        for (String id : new ArrayList<>(on.shown)) on.notifyChildrenChanged(id);
    }

    @Override public BrowserRoot onGetRoot(String who, int uid, Bundle hints) {
        if (!trusted(who, uid)) return null;
        // The system's card for going on with the last song: nothing can play before the app is open.
        if (hints != null && hints.getBoolean(BrowserRoot.EXTRA_RECENT)) return null;
        Bundle more = new Bundle();
        more.putBoolean(MediaConstants.BROWSER_SERVICE_EXTRAS_KEY_SEARCH_SUPPORTED, true);
        more.putInt(MediaConstants.DESCRIPTION_EXTRAS_KEY_CONTENT_STYLE_BROWSABLE, MediaConstants.DESCRIPTION_EXTRAS_VALUE_CONTENT_STYLE_GRID_ITEM);
        more.putInt(MediaConstants.DESCRIPTION_EXTRAS_KEY_CONTENT_STYLE_PLAYABLE, MediaConstants.DESCRIPTION_EXTRAS_VALUE_CONTENT_STYLE_LIST_ITEM);
        return new BrowserRoot("root", more);
    }

    /** What is in the library is nobody else's business: only the system, what came with the phone, and Android Auto from the Play store. */
    private boolean trusted(String who, int uid) {
        if (uid == Process.SYSTEM_UID || uid == Process.myUid()) return true;
        PackageManager all = getPackageManager();
        try {
            ApplicationInfo about = all.getApplicationInfo(who, 0);
            if (about.uid != uid) return false;
            if ((about.flags & (ApplicationInfo.FLAG_SYSTEM | ApplicationInfo.FLAG_UPDATED_SYSTEM_APP)) != 0) return true;
            @SuppressWarnings("deprecation") // What replaced it needs Android 11.
            String from = all.getInstallerPackageName(who);
            return who.equals("com.google.android.projection.gearhead") && "com.android.vending".equals(from);
        } catch (PackageManager.NameNotFoundException | IllegalArgumentException e) {
            return false;
        }
    }

    @Override public void onLoadChildren(String id, Result<List<MediaBrowserCompat.MediaItem>> to) {
        if (!id.startsWith("find|")) shown.add(id);
        load(id, to);
    }

    @Override public void onSearch(String text, Bundle more, Result<List<MediaBrowserCompat.MediaItem>> to) {
        load("find|" + text.trim(), to);
    }

    private void load(String id, Result<List<MediaBrowserCompat.MediaItem>> to) {
        String said = ask("open\t" + id);
        if (!"wait".equals(said)) { to.sendResult(rows(said)); return; }
        to.detach();
        again(id, to, android.os.SystemClock.elapsedRealtime() + PATIENCE);
    }

    private void again(String id, Result<List<MediaBrowserCompat.MediaItem>> to, long until) {
        handler.postDelayed(() -> {
            if (MainActivity.on != null) MainActivity.on.stir();
            String said = ask("list\t" + id);
            if (!"wait".equals(said)) to.sendResult(rows(said));
            else if (android.os.SystemClock.elapsedRealtime() < until) again(id, to, until);
            else to.sendResult(rows("ok\nn\tnone\tCan't reach YouTube Music"));
        }, STEP);
    }

    /** Null when the app isn't open. */
    private static String ask(String what) {
        if (MainActivity.on == null) return null;
        byte[] said = MainActivity.car(what.getBytes(StandardCharsets.UTF_8));
        return said == null || said.length == 0 ? null : new String(said, StandardCharsets.UTF_8);
    }

    /** Plays the row `id`, and keeps the app going until its own service does. */
    static void play(String id) {
        ask("play\t" + id);
        chase(android.os.SystemClock.elapsedRealtime() + PATIENCE);
    }
    private static void chase(long until) {
        if (MainActivity.on == null) return;
        MainActivity.on.stir();
        if (PlaybackService.on == null && android.os.SystemClock.elapsedRealtime() < until) handler.postDelayed(() -> chase(until), STEP);
    }

    /** The rows of `car_rows` as the car wants them. */
    private List<MediaBrowserCompat.MediaItem> rows(String said) {
        List<MediaBrowserCompat.MediaItem> out = new ArrayList<>();
        if (said == null) said = "ok\nn\tnone\t" + CLOSED;
        String[] lines = said.split("\n", -1);
        for (int i = 1; i < lines.length; i++) {
            String[] x = lines[i].split("\t", -1);
            if (x.length < 3) continue;
            String kind = x[0], id = x[1];
            MediaDescriptionCompat.Builder about = new MediaDescriptionCompat.Builder().setMediaId(id).setTitle(x[2]);
            if (x.length > 3 && !x[3].isEmpty()) about.setSubtitle(x[3]);
            Uri picture = icon(id, kind);
            if (picture == null && x.length > 4 && !x[4].isEmpty()) picture = CarCover.uri(x[4]);
            if (picture != null) about.setIconUri(picture);
            Bundle more = new Bundle();
            if (x.length > 5 && !x[5].isEmpty()) more.putString(MediaConstants.DESCRIPTION_EXTRAS_KEY_CONTENT_STYLE_GROUP_TITLE, x[5]);
            boolean leads = kind.equals("f") || kind.equals("g");
            if (leads) more.putInt(MediaConstants.DESCRIPTION_EXTRAS_KEY_CONTENT_STYLE_BROWSABLE, id.equals("library") || id.equals("moods")
                ? MediaConstants.DESCRIPTION_EXTRAS_VALUE_CONTENT_STYLE_LIST_ITEM : MediaConstants.DESCRIPTION_EXTRAS_VALUE_CONTENT_STYLE_GRID_ITEM);
            if (!more.isEmpty()) about.setExtras(more);
            // A row that is neither of the two isn't shown at all.
            out.add(new MediaBrowserCompat.MediaItem(about.build(), leads ? MediaBrowser.MediaItem.FLAG_BROWSABLE : MediaBrowser.MediaItem.FLAG_PLAYABLE));
        }
        return out;
    }

    private Uri icon(String id, String kind) {
        String name;
        if (kind.equals("m")) name = "ic_auto_shuffle_tile";
        else switch (id) {
            case "home": name = "ic_auto_tab_quick_picks"; break;
            case "lately": name = "ic_auto_tab_recent"; break;
            case "liked": name = "ic_auto_tab_liked"; break;
            case "library": name = "ic_auto_tab_library"; break;
            case "lists": name = "ic_auto_row_playlists"; break;
            case "moods": name = "ic_auto_row_explore"; break;
            case "saved": name = "ic_auto_row_downloads"; break;
            case "all": name = "ic_auto_row_on_device"; break;
            default: return null;
        }
        return Uri.parse("android.resource://" + getPackageName() + "/drawable/" + name);
    }
}
