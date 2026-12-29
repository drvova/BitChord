package com.music.bitchord.blood;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.WindowManager;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.math.BigInteger;
import java.net.InetAddress;
import java.net.Proxy;
import java.net.Socket;
import java.nio.ByteBuffer;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.security.GeneralSecurityException;
import java.security.KeyFactory;
import java.security.KeyPair;
import java.security.KeyPairGenerator;
import java.security.MessageDigest;
import java.security.spec.PKCS8EncodedKeySpec;
import java.security.spec.X509EncodedKeySpec;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/**
 * Puts the watch app on a watch that hasn't got it: the other half of `WatchInstaller.kt`. The watch's wireless debugging is
 * found on the Wi-Fi, and this phone is the computer that debugs it. app/watch_install.blood says when, and shows how it goes.
 * On the main thread, but for what talks to the watch.
 */
final class WatchInstall {
    private static final String PAIRING = "_adb-tls-pairing._tcp", LINE = "_adb-tls-connect._tcp";
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    private static final ExecutorService WORK = Executors.newSingleThreadExecutor();
    /** When to say what may be wrong, and when to give up. */
    static int hintMs = 20_000, giveUpMs = 300_000, lineMs = 15_000;

    /** Where something was found. */
    static final class Place {
        final InetAddress host;
        final int port;
        Place(InetAddress host, int port) { this.host = host; this.port = port; }
        /** As the watch writes it under its code. */
        String text() { return host.getHostAddress() + ":" + port; }
    }

    /** The watches that show a code, by the name they go by, and those that take a line. Under its own lock. */
    private static final Map<String, Place> showing = new LinkedHashMap<>(), lines = new LinkedHashMap<>();
    private static NsdManager finder;
    private static final List<NsdManager.DiscoveryListener> listeners = new ArrayList<>();
    private static final ArrayDeque<Runnable> asks = new ArrayDeque<>();
    private static boolean asking;
    /** Counts what was begun, so that what belongs to something that is over can tell. */
    private static volatile int look, job;
    private static volatile Socket socket;

    private WatchInstall() {}

    private static void tell(String line) {
        Wrist.tell("install\t" + line);
        if (MainActivity.on != null) MainActivity.on.order(MainActivity.NONE, 0);
    }

    /** A window opened, with an app in it that knows nothing yet. */
    static void open(Context c) {
        stop(c);
        if (WatchApp.carried(c) != null) Wrist.tell("install\tcan");
    }

    static void order(Context c, String[] o) {
        switch (o.length > 1 ? o[1] : "") {
            case "look": look(c.getApplicationContext()); break;
            case "go": if (o.length > 3) go(c.getApplicationContext(), o[2], o[3]); break;
            case "stop": stop(c); break;
            default:
        }
    }

    // Finding it.

    private static void look(Context c) {
        stop(c);
        awake(true);
        int mine = ++look;
        finder = c.getSystemService(NsdManager.class);
        if (finder == null) { tell("failed\tnone"); return; }
        discover(mine, PAIRING, showing);
        discover(mine, LINE, lines);
        MAIN.postDelayed(() -> { if (mine == look && none()) tell("hint\t" + (wifi(c) == null ? "nowifi" : "slow")); }, hintMs);
        MAIN.postDelayed(() -> { if (mine == look && none()) { stop(c); tell("failed\t" + (wifi(c) == null ? "nowifi" : "none")); } }, giveUpMs);
    }
    private static boolean none() { synchronized (lines) { return showing.isEmpty(); } }

    private static void discover(int mine, String type, Map<String, Place> into) {
        NsdManager.DiscoveryListener l = new NsdManager.DiscoveryListener() {
            @Override public void onServiceFound(NsdServiceInfo s) { MAIN.post(() -> { if (mine == look) { asks.add(() -> ask(mine, s, into, 8)); next(); } }); }
            @Override public void onServiceLost(NsdServiceInfo s) {
                MAIN.post(() -> { if (mine != look) return; synchronized (lines) { into.remove(s.getServiceName()); } if (into == showing) list(); });
            }
            @Override public void onDiscoveryStarted(String t) {}
            @Override public void onDiscoveryStopped(String t) {}
            @Override public void onStartDiscoveryFailed(String t, int code) { Log.w("BitChord", "can't look for a watch: " + code); }
            @Override public void onStopDiscoveryFailed(String t, int code) {}
        };
        try { finder.discoverServices(type, NsdManager.PROTOCOL_DNS_SD, l); listeners.add(l); } catch (RuntimeException e) { Log.w("BitChord", "can't look for a watch", e); }
    }
    /** Android before 14 answers one question at a time. */
    private static void next() { if (!asking && !asks.isEmpty()) { asking = true; asks.poll().run(); } }
    @SuppressWarnings("deprecation") // What replaced it needs Android 14.
    private static void ask(int mine, NsdServiceInfo s, Map<String, Place> into, int tries) {
        if (mine != look) { asking = false; next(); return; }
        finder.resolveService(s, new NsdManager.ResolveListener() {
            @Override public void onResolveFailed(NsdServiceInfo i, int code) {
                MAIN.post(() -> {
                    asking = false;
                    next();
                    // It may still be busy with a question from before.
                    if (tries > 1) MAIN.postDelayed(() -> { if (mine == look) { asks.add(() -> ask(mine, s, into, tries - 1)); next(); } }, 500);
                });
            }
            @Override public void onServiceResolved(NsdServiceInfo i) {
                MAIN.post(() -> {
                    asking = false;
                    if (mine == look && i.getHost() != null) {
                        synchronized (lines) { into.put(s.getServiceName(), new Place(i.getHost(), i.getPort())); lines.notifyAll(); }
                        if (into == showing) list();
                    }
                    next();
                });
            }
        });
    }
    /** Tells the app who shows a code. */
    private static void list() {
        StringBuilder all = new StringBuilder("found");
        synchronized (lines) { for (Map.Entry<String, Place> e : showing.entrySet()) all.append('\t').append(Wrist.clean(e.getKey())).append('\t').append(e.getValue().text()); }
        tell(all.toString());
    }

    /** Ends all of it, also in the middle of an install. */
    static void stop(Context c) {
        look++;
        job++;
        for (NsdManager.DiscoveryListener l : listeners) try { finder.stopServiceDiscovery(l); } catch (RuntimeException e) { /* It never began. */ }
        listeners.clear();
        asks.clear();
        asking = false;
        synchronized (lines) { showing.clear(); lines.clear(); lines.notifyAll(); }
        awake(false);
        Socket s = socket;
        // Closing says goodbye to the watch, and that is not for the main thread.
        if (s != null) new Thread(() -> close(s)).start();
    }
    private static void close(Socket s) { try { s.close(); } catch (IOException e) { /* It is closed all the same. */ } }

    /** A phone that falls asleep in the middle would freeze this. */
    private static void awake(boolean on) {
        MainActivity a = MainActivity.on;
        if (a == null || a.getWindow() == null) return;
        if (on) a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON); else a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    // Pairing and installing.

    private static void go(Context c, String name, String code) {
        Place place;
        synchronized (lines) { place = showing.get(name); }
        if (place == null) { tell("failed\tgone"); return; }
        int mine = ++job;
        WORK.execute(() -> {
            String trouble;
            try { put(c, mine, place, code); trouble = null; }
            catch (Adb.Trouble e) { trouble = e.word + "\t" + Wrist.clean(e.detail); }
            catch (IOException e) { trouble = "lost"; }
            catch (Exception e) { trouble = "odd"; Log.w("BitChord", "no install on the watch", e); }
            finally { Socket s = socket; socket = null; if (s != null) close(s); }
            String why = trouble;
            if (why != null && mine == job) Log.w("BitChord", "nothing installed on the watch: " + why);
            MAIN.post(() -> {
                if (mine != job) return;
                if (why == null) { stop(c); tell("done"); } else tell("failed\t" + why);
            });
        });
    }

    private static void put(Context c, int mine, Place place, String code) throws Exception {
        long size = check(c);
        KeyPair key = key(c);
        String who = Adb.pair(call(c, mine, place), code, key);
        close(socket);
        report(mine, "sending\t0");
        try (Adb adb = new Adb(call(c, mine, line(mine, who)), key)) {
            // The phone may see other things that can be debugged, and this belongs on none of them.
            if (!adb.run("getprop ro.build.characteristics").contains("watch")) throw new Adb.Trouble("nowatch", "");
            int[] told = {0};
            try (InputStream apk = c.getAssets().open(WatchApp.APK)) {
                adb.install(apk, size, at -> { int part = (int) (at * 100 / size); if (part != told[0]) { told[0] = part; report(mine, "sending\t" + part); } });
            }
            // An app that was never opened isn't woken for the phone, so it couldn't say that it is there.
            try { adb.run("am start -n " + c.getPackageName() + "/com.music.bitchord.wear.WearActivity"); } catch (IOException e) { Log.w("BitChord", "couldn't open the watch app", e); }
        }
    }
    private static void report(int mine, String line) { MAIN.post(() -> { if (mine == job) tell(line); }); }

    /** The size of the watch app in here, which has to be the one that was built with it. */
    static long check(Context c) throws IOException {
        MessageDigest sum = AdbTls.digest();
        long size = 0;
        try (InputStream in = c.getAssets().open(WatchApp.APK)) {
            byte[] b = new byte[65536];
            for (int n; (n = in.read(b)) > 0; size += n) sum.update(b, 0, n);
        }
        if (!String.format("%064x", new BigInteger(1, sum.digest())).equals(WatchApp.carried(c))) throw new Adb.Trouble("damaged", "");
        return size;
    }

    /** Where the watch that was paired takes a line. It may only say so now. */
    private static Place line(int mine, String who) throws Exception {
        long until = System.nanoTime() + lineMs * 1_000_000L;
        synchronized (lines) {
            while (mine == job) {
                // A name that was taken already gets a number in brackets.
                for (Map.Entry<String, Place> e : lines.entrySet()) if (!who.isEmpty() && (e.getKey().equals(who) || e.getKey().startsWith(who + " ("))) return e.getValue();
                long left = (until - System.nanoTime()) / 1_000_000;
                if (left <= 0) throw new Adb.Trouble("noline", "");
                lines.wait(left);
            }
        }
        throw new IOException("stopped");
    }

    private static Socket call(Context c, int mine, Place to) throws IOException {
        Socket s = new Socket(Proxy.NO_PROXY);
        Network wifi = wifi(c);
        // Mobile data may be what everything else goes over.
        if (wifi != null) try { wifi.bindSocket(s); } catch (IOException e) { Log.w("BitChord", "not bound to the Wi-Fi", e); }
        socket = s;
        // It may have been stopped just before there was something to close.
        if (mine != job) { close(s); throw new IOException("stopped"); }
        return Adb.call(s, to.host, to.port);
    }
    @SuppressWarnings("deprecation") // All of them is what is meant.
    private static Network wifi(Context c) {
        ConnectivityManager all = c.getSystemService(ConnectivityManager.class);
        for (Network n : all.getAllNetworks()) {
            NetworkCapabilities can = all.getNetworkCapabilities(n);
            if (can != null && can.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) && !can.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) return n;
        }
        return null;
    }

    /** What the watch knows this phone by. It is made once, stays in the app's own folder, and is in no backup. */
    static KeyPair key(Context c) throws IOException, GeneralSecurityException {
        File file = new File(c.getNoBackupFilesDir(), "adbkey");
        if (file.exists()) try {
            // The open half has its size before it. Android's private one doesn't always tell what it is.
            ByteBuffer all = ByteBuffer.wrap(Files.readAllBytes(file.toPath()));
            byte[] open = new byte[all.getShort()], own = new byte[all.remaining() - open.length];
            all.get(open).get(own);
            KeyFactory rsa = KeyFactory.getInstance("RSA");
            return new KeyPair(rsa.generatePublic(new X509EncodedKeySpec(open)), rsa.generatePrivate(new PKCS8EncodedKeySpec(own)));
        } catch (GeneralSecurityException | RuntimeException e) { Log.w("BitChord", "a new key for the watch"); }
        KeyPairGenerator make = KeyPairGenerator.getInstance("RSA");
        make.initialize(2048);
        KeyPair key = make.generateKeyPair();
        byte[] open = key.getPublic().getEncoded(), own = key.getPrivate().getEncoded();
        File half = new File(file.getPath() + ".new");
        Files.write(half.toPath(), ByteBuffer.allocate(2 + open.length + own.length).putShort((short) open.length).put(open).put(own).array());
        Files.move(half.toPath(), file.toPath(), StandardCopyOption.REPLACE_EXISTING);
        return key;
    }
}
