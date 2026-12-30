package com.music.bitchord.blood;

import android.content.Context;
import android.content.pm.PackageManager;
import android.media.AudioDeviceCallback;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import com.google.android.gms.tasks.Tasks;
import com.google.android.gms.wearable.CapabilityClient;
import com.google.android.gms.wearable.DataMap;
import com.google.android.gms.wearable.Node;
import com.google.android.gms.wearable.PutDataMapRequest;
import com.google.android.gms.wearable.Wearable;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.Collection;
import java.util.List;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;

/**
 * The watch as what plays, and the phone's outputs for it to choose from. app/wrist.blood decides everything: this takes
 * it news, a line each, and does what comes back. Main thread only, but for what goes to the watch.
 */
final class Wrist {
    private static final String ROOT = "/bitchord/speaker/";
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    /** One thread, so what the watch is told gets there in order. */
    private static final ExecutorService LINE = Executors.newSingleThreadExecutor();

    /** The watch in reach, and its volume when it plays. */
    static String node = "", name = "";
    static int level, most;
    /** What the app hasn't heard yet. */
    private static String news = "";
    private static String toldNear, toldPlaces, toldLock = "", toldIcon = "";
    /** An output, or 0 for the one Android picks. */
    private static int chosen;
    private static boolean asked, listening, moved = true, television;
    private static List<Place> places = new ArrayList<>();

    private Wrist() {}

    /** Somewhere the sound can come out: a line of `AudioRouting.outputs`. */
    static final class Place {
        int id, rank;
        String name, kind;
        /** Where Android sends it by itself. */
        boolean main;
    }

    /** A window opened, with an app in it that knows nothing yet. */
    static void open(Context c) {
        news = "";
        toldNear = toldPlaces = null;
        toldLock = "";
        chosen = 0;
        level = most = 0;
        moved = true;
        television = c.getPackageManager().hasSystemFeature(PackageManager.FEATURE_LEANBACK);
        if (!television) WatchInstall.open(c);
        if (listening) return;
        listening = true;
        c.getApplicationContext().getSystemService(AudioManager.class).registerAudioDeviceCallback(new AudioDeviceCallback() {
            @Override public void onAudioDevicesAdded(AudioDeviceInfo[] d) { changed(); }
            @Override public void onAudioDevicesRemoved(AudioDeviceInfo[] d) { changed(); }
        }, MAIN);
    }
    private static void changed() { moved = true; wake(); }

    /** The app goes, and the watch has nobody to play for. */
    static void close(Context c) {
        WatchInstall.stop(c);
        MainActivity.Card card = MainActivity.Card.read();
        if (card != null && card.onWatch()) say(c, "stop", new byte[0]);
    }

    /** Who has the watch app and is in reach. */
    static void seen(Collection<Node> nodes) {
        Node one = null;
        for (Node n : nodes) if (one == null || n.isNearby() && !one.isNearby()) one = n;
        node = one == null ? "" : one.getId();
        name = one == null ? "" : one.getDisplayName();
        wake();
    }

    static void tell(String line) { news = news.isEmpty() ? line : news + "\n" + line; }
    /** The same for something that shouldn't wait. */
    static void hear(String line) { tell(line); wake(); }
    private static void wake() { if (MainActivity.on != null) MainActivity.on.order(MainActivity.NONE, 0); }

    /** Gives the app its news, and does what it wants. True when there was any. Called several times a second. */
    static boolean turn(Context c) {
        if (moved) { moved = false; places = places(c); }
        String near = name.isEmpty() ? "far" : "near\t" + clean(name);
        if (!near.equals(toldNear)) {
            toldNear = near;
            tell(near);
            if (name.isEmpty()) tell("app\t0\t"); else WatchApp.look(c);
        }
        String all = "places";
        for (Place p : places) all += "\nplace\t" + p.id + "\t" + (p.main ? 1 : 0) + "\t" + (p.kind.equals("PHONE") ? 1 : 0) + "\t" + label(p);
        // A television has nothing to choose.
        if (!television && !all.equals(toldPlaces)) {
            toldPlaces = all;
            tell(all + "\nplaced");
            if (asked) outputs(c);
        }
        String may = television ? "" : "lock\t" + (Lock.allowed(c) ? 1 : 0);
        if (!may.equals(toldLock)) { toldLock = may; tell(may); }
        // A television shows a banner instead.
        if (!television && toldIcon.isEmpty()) { toldIcon = Dress.icon(c); tell("icon\t" + toldIcon); }
        String said = news;
        byte[] raw = MainActivity.watch(said.getBytes(StandardCharsets.UTF_8));
        String[] lines = raw == null ? new String[0] : new String(raw, StandardCharsets.UTF_8).split("\n");
        // The app isn't up yet.
        if (lines.length == 0 || !lines[0].equals("ok")) return false;
        news = "";
        for (int i = 1; i < lines.length; ) {
            String[] cells = lines[i++].split("\t", -1);
            ArrayList<DataMap> tracks = new ArrayList<>();
            while (i < lines.length && lines[i].startsWith("track\t")) {
                String[] t = lines[i++].split("\t", -1);
                if (t.length < 5) continue;
                DataMap m = new DataMap();
                m.putString("media_id", t[1]);
                m.putString("title", t[2]);
                m.putString("artist", t[3]);
                m.putString("uri", t[4]);
                tracks.add(m);
            }
            carry(c, cells, tracks);
        }
        return !said.isEmpty();
    }

    private static void carry(Context c, String[] order, ArrayList<DataMap> tracks) {
        String value = order.length > 1 ? order[1] : "";
        switch (order[0]) {
            case "load": case "ahead":
                DataMap m = new DataMap();
                m.putDataMapArrayList("tracks", tracks);
                if (order.length > 3) {
                    m.putLong("position_ms", Long.parseLong(order[1]));
                    m.putBoolean("playing", order[2].equals("1"));
                    m.putInt("repeat", Integer.parseInt(order[3]));
                }
                say(c, order[0], m.toByteArray());
                break;
            case "jump": case "play": case "pause": case "seek": case "repeat": case "volume": case "stop":
                say(c, order[0], value.getBytes(StandardCharsets.UTF_8));
                break;
            case "place": chosen = Integer.parseInt(value); if (asked) outputs(c); break;
            case "lock": Lock.ask(c); break;
            case "icon": Dress.icon(c, value); break;
            case "window": Dress.window(MainActivity.on, value); break;
            case "look": WatchApp.look(c); break;
            case "update": WatchApp.send(c); break;
            case "install": WatchInstall.order(c, order); break;
            case "beacon": Beacon.order(c, order); break;
            default:
        }
    }

    /** Tells the watch's player something. When that doesn't get there, it isn't what plays any more. */
    private static void say(Context c, String what, byte[] value) {
        Context app = c.getApplicationContext();
        LINE.execute(() -> {
            boolean there = false;
            for (int i = 0; i < 2 && !there; i++) there = deliver(app, ROOT + what, value);
            if (!there && !what.equals("stop")) MAIN.post(() -> { tell("lost"); wake(); });
        });
    }
    /** Waits for it. */
    static boolean deliver(Context app, String path, byte[] value) {
        try {
            String to = node;
            if (to.isEmpty()) {
                for (Node n : Tasks.await(Wearable.getCapabilityClient(app).getCapability("bitchord_watch", CapabilityClient.FILTER_REACHABLE), 5, TimeUnit.SECONDS).getNodes()) to = n.getId();
                if (to.isEmpty()) return false;
            }
            Tasks.await(Wearable.getMessageClient(app).sendMessage(to, path, value), 10, TimeUnit.SECONDS);
            return true;
        } catch (Exception e) {
            Log.w("BitChord", "the watch didn't get " + path, e);
            return false;
        }
    }

    /** What the watch's player says of itself. */
    static void status(Context c, String from, byte[] raw) {
        DataMap m;
        try { m = DataMap.fromByteArray(raw); } catch (RuntimeException e) { return; }
        MainActivity.Card card = MainActivity.on == null ? null : MainActivity.Card.read();
        if (card == null || !card.onWatch()) {
            // It plays for an app that was closed since.
            if (m.getBoolean("playing")) { if (node.isEmpty() && from != null) node = from; say(c, "stop", new byte[0]); }
            return;
        }
        level = m.getInt("volume");
        most = m.getInt("volume_max");
        tell("status\t" + m.getString("media_id", "") + "\t" + m.getInt("state") + "\t" + (m.getBoolean("playing") ? 1 : 0) + "\t" + (m.getBoolean("advancing") ? 1 : 0)
            + "\t" + m.getLong("position_ms") + "\t" + m.getLong("duration_ms") + "\t" + level + "\t" + most);
        wake();
    }

    static void volume(Context c, String to) { say(c, "volume", to.getBytes(StandardCharsets.UTF_8)); }

    /** The watch wants to be what plays. */
    static void start(Context c) {
        // It is there, whatever was heard of it before.
        if (name.isEmpty()) {
            name = "Watch";
            // The app doesn't start on a watch it hasn't heard of.
            tell(toldNear = "near\t" + name);
        }
        tell("start");
        wake();
        MainActivity.Card card = MainActivity.on == null ? null : MainActivity.Card.read();
        // Without the service Android would freeze the app, and the watch would run dry.
        if (card != null && card.onWatch() && MainActivity.on.stranded()) { tell("back\t0"); wake(); }
    }
    static void select(Context c, int id) { asked = true; tell("select\t" + id); wake(); }

    /** Lists the phone's outputs for the watch. */
    static void outputs(Context c) {
        asked = true;
        MainActivity.Card card = MainActivity.on == null ? null : MainActivity.Card.read();
        boolean there = card != null && card.onWatch();
        ArrayList<DataMap> all = new ArrayList<>();
        for (Place p : places) {
            DataMap m = new DataMap();
            m.putInt("output_id", p.id);
            m.putString("output_name", p.name);
            m.putString("output_kind", p.kind);
            m.putBoolean("output_active", !there && (chosen == 0 ? p.main : p.id == chosen));
            all.add(m);
        }
        PutDataMapRequest r = PutDataMapRequest.create("/bitchord/outputs");
        r.getDataMap().putDataMapArrayList("outputs", all);
        r.getDataMap().putBoolean("watch_speaker", there);
        r.getDataMap().putLong("position_at", System.currentTimeMillis());
        Watch.send(c, r);
    }

    // The rest is `AudioRouting.kt`, which says why.

    private static List<Place> places(Context c) {
        AudioManager audio = c.getSystemService(AudioManager.class);
        ArrayList<Place> all = new ArrayList<>();
        int best = 9;
        Place first = null;
        for (AudioDeviceInfo d : audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
            Place p = place(d.getId(), d.getType(), d.getProductName() == null ? "" : d.getProductName().toString().trim());
            if (p == null) continue;
            // Android's own order.
            int order = " BLUETOOTH WIRED USB HDMI PHONE".indexOf(" " + p.kind);
            if (first == null || order < best) { best = order; first = p; }
            int same = -1;
            for (int i = 0; i < all.size(); i++) if (all.get(i).kind.equals(p.kind) && all.get(i).name.equals(p.name)) same = i;
            if (same < 0) all.add(p); else if (p.rank < all.get(same).rank) all.set(same, p);
        }
        for (Place p : all) p.main = first != null && p.kind.equals(first.kind) && p.name.equals(first.name);
        all.sort(java.util.Comparator.comparingInt(p -> KINDS.indexOf(p.kind)));
        return all;
    }
    private static final List<String> KINDS = java.util.Arrays.asList("PHONE", "WIRED", "USB", "BLUETOOTH", "HDMI", "OTHER");

    /** Null for what nobody listens to music with. A headset's telephone side is one: music sent there comes out of the phone. */
    static Place place(int id, int type, String name) {
        Place p = new Place();
        p.id = id;
        p.rank = 2;
        switch (type) {
            case AudioDeviceInfo.TYPE_BUILTIN_SPEAKER: p.kind = "PHONE"; break;
            case AudioDeviceInfo.TYPE_WIRED_HEADPHONES: case AudioDeviceInfo.TYPE_WIRED_HEADSET:
            case AudioDeviceInfo.TYPE_LINE_ANALOG: case AudioDeviceInfo.TYPE_AUX_LINE: p.kind = "WIRED"; break;
            case AudioDeviceInfo.TYPE_USB_DEVICE: case AudioDeviceInfo.TYPE_USB_HEADSET: case AudioDeviceInfo.TYPE_USB_ACCESSORY: p.kind = "USB"; break;
            case AudioDeviceInfo.TYPE_BLUETOOTH_A2DP: p.kind = "BLUETOOTH"; p.rank = 0; break;
            case AudioDeviceInfo.TYPE_BLE_HEADSET: case AudioDeviceInfo.TYPE_BLE_SPEAKER: p.kind = "BLUETOOTH"; p.rank = 1; break;
            case AudioDeviceInfo.TYPE_BLE_BROADCAST: case AudioDeviceInfo.TYPE_HEARING_AID: p.kind = "BLUETOOTH"; break;
            case AudioDeviceInfo.TYPE_HDMI: case AudioDeviceInfo.TYPE_HDMI_ARC: p.kind = "HDMI"; break;
            default: return null;
        }
        // The phone's model is not what anybody calls the thing in their ears. The watch has words for these two.
        p.name = p.kind.equals("PHONE") || p.kind.equals("WIRED") ? "" : name;
        return p;
    }
    private static String label(Place p) {
        if (!p.name.isEmpty()) return clean(p.name);
        switch (p.kind) {
            case "PHONE": return "This phone";
            case "WIRED": return "Wired headphones";
            case "USB": return "USB audio";
            case "HDMI": return "HDMI";
            default: return "Bluetooth";
        }
    }
    static String clean(String s) { return s.replace('\n', ' ').replace('\t', ' '); }
}
