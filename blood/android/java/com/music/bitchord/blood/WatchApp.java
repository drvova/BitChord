package com.music.bitchord.blood;

import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Handler;
import android.os.Looper;
import android.os.Parcel;
import android.os.ResultReceiver;
import android.util.Log;
import com.google.android.gms.tasks.Tasks;
import com.google.android.gms.wearable.ChannelClient;
import com.google.android.gms.wearable.DataItem;
import com.google.android.gms.wearable.DataItemBuffer;
import com.google.android.gms.wearable.DataMap;
import com.google.android.gms.wearable.DataMapItem;
import com.google.android.gms.wearable.Wearable;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.util.concurrent.CompletableFuture;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.TimeoutException;

/**
 * Which build of the watch app is on the watch, and sending it the one in here: the half of `WatchInstaller.kt` that needs
 * no debugging over Wi-Fi. The app there hands what it gets to Android's installer. wear.sh puts the watch app in here.
 */
final class WatchApp {
    private static final String APK = "wear/BitChordWear.apk", SUM = "wear/BitChordWear.sha256";
    private static final Handler MAIN = new Handler(Looper.getMainLooper());
    /** Not the one the watch's player is told things on: this takes minutes. */
    private static final ExecutorService WORK = Executors.newSingleThreadExecutor();
    private static boolean sending;

    private WatchApp() {}

    private static void tell(boolean fresher, String text) {
        MAIN.post(() -> { Wrist.tell("app\t" + (fresher ? 1 : 0) + "\t" + Wrist.clean(text)); if (MainActivity.on != null) MainActivity.on.order(MainActivity.NONE, 0); });
    }

    /** The sum of the watch app in here, or null when this build has none. */
    static String carried(Context c) {
        try (InputStream in = c.getAssets().open(SUM)) {
            byte[] sum = new byte[64];
            new java.io.DataInputStream(in).readFully(sum);
            return new String(sum, StandardCharsets.UTF_8);
        } catch (IOException e) { return null; }
    }

    /** Asks the watch what it has. Main thread, as the next. */
    static void look(Context c) {
        if (sending) return;
        Context app = c.getApplicationContext();
        String node = Wrist.node;
        WORK.execute(() -> {
            if (node.isEmpty()) return;
            tell(false, "Checking\u2026");
            DataMap has = ask(app, node);
            String sum = carried(app);
            if (has == null) tell(false, "BitChord isn't on this watch");
            else if (sum == null) tell(false, "Installed \u00b7 " + has.getString("version_name", ""));
            else if (sum.equals(has.getString("apk_sha256", ""))) tell(false, "Up to date \u00b7 " + has.getString("version_name", ""));
            else tell(true, "Update available");
        });
    }

    private static DataMap ask(Context app, String node) {
        long at = System.currentTimeMillis();
        if (!Wrist.deliver(app, "/bitchord/watch/info_request", new byte[0])) return null;
        Uri from = new Uri.Builder().scheme("wear").authority(node).path("/bitchord/watch/info").build();
        for (int i = 0; i < 24; i++) {
            try {
                DataItemBuffer all = Tasks.await(Wearable.getDataClient(app).getDataItems(from), 5, TimeUnit.SECONDS);
                DataMap found = null;
                for (DataItem one : all) found = DataMapItem.fromDataItem(one).getDataMap();
                all.release();
                // Not one left from the last time. The watch keeps the phone's time, or nearly.
                if (found != null && found.getLong("position_at") >= at - 5000) return found;
                Thread.sleep(500);
            } catch (InterruptedException e) {
                return null;
            } catch (Exception e) {
                Log.w("BitChord", "no word from the watch", e);
            }
        }
        return null;
    }

    /** Sends the watch the app that is in here. */
    static void send(Context c) {
        if (sending || carried(c) == null || Wrist.node.isEmpty()) return;
        sending = true;
        Context app = c.getApplicationContext();
        String node = Wrist.node;
        tell(false, "Sending to your watch\u2026");
        WORK.execute(() -> {
            String trouble = null;
            try { pass(app, node); } catch (Exception e) { Log.w("BitChord", "no update of the watch", e); trouble = e.getMessage() == null ? e.toString() : e.getMessage(); }
            if (trouble == null) { open(app, node); tell(false, "Sent. Finish on your watch if it asks"); }
            else tell(true, "Couldn't send the update (" + trouble + ")");
            boolean sent = trouble == null;
            MAIN.postDelayed(() -> { sending = false; if (sent) look(app); }, sent ? 20_000 : 0);
        });
    }

    private static void pass(Context app, String node) throws Exception {
        // Play services wants a file, and carries it by itself.
        File file = new File(app.getCacheDir(), "BitChordWear.apk");
        try (InputStream in = app.getAssets().open(APK)) { Files.copy(in, file.toPath(), StandardCopyOption.REPLACE_EXISTING); }
        ChannelClient client = Wearable.getChannelClient(app);
        try {
            ChannelClient.Channel channel = Tasks.await(client.openChannel(node, "/bitchord/watch/apk"), 20, TimeUnit.SECONDS);
            CompletableFuture<Integer> closed = new CompletableFuture<>();
            ChannelClient.ChannelCallback heard = new ChannelClient.ChannelCallback() {
                @Override public void onOutputClosed(ChannelClient.Channel ch, int reason, int code) { closed.complete(reason); }
            };
            Tasks.await(client.registerChannelCallback(channel, heard), 10, TimeUnit.SECONDS);
            try {
                Tasks.await(client.sendFile(channel, Uri.fromFile(file)), 20, TimeUnit.SECONDS);
                int reason;
                // A few megabytes over Bluetooth are a minute or so.
                try { reason = closed.get(5, TimeUnit.MINUTES); } catch (TimeoutException e) { reason = ChannelClient.ChannelCallback.CLOSE_REASON_CONNECTION_TIMEOUT; }
                if (reason == ChannelClient.ChannelCallback.CLOSE_REASON_CONNECTION_TIMEOUT) throw new IOException("the watch didn't answer");
                if (reason == ChannelClient.ChannelCallback.CLOSE_REASON_DISCONNECTED) throw new IOException("the watch disconnected");
                if (reason != ChannelClient.ChannelCallback.CLOSE_REASON_NORMAL) throw new IOException("the transfer stopped");
            } finally {
                client.unregisterChannelCallback(channel, heard);
            }
        } finally {
            file.delete();
        }
    }

    /**
     * Brings the watch app to the front there, which is where Android can ask about the update. This is what androidx's
     * `RemoteActivityHelper` sends to the watch's companion app.
     */
    private static void open(Context app, String node) {
        try {
            String companion = Tasks.await(Wearable.getNodeClient(app).getCompanionPackageForNode(node), 10, TimeUnit.SECONDS);
            Intent page = new Intent(Intent.ACTION_VIEW, Uri.parse("bitchord-wear://" + app.getPackageName() + "/update")).addCategory(Intent.CATEGORY_BROWSABLE);
            app.sendBroadcast(remote(page, node, companion == null ? "com.google.android.wearable.app" : companion));
        } catch (Exception e) {
            Log.w("BitChord", "couldn't open the watch app", e);
        }
    }
    static Intent remote(Intent page, String node, String companion) {
        // As the class the other process knows.
        Parcel p = Parcel.obtain();
        new ResultReceiver(null).writeToParcel(p, 0);
        p.setDataPosition(0);
        ResultReceiver back = ResultReceiver.CREATOR.createFromParcel(p);
        p.recycle();
        String extra = "com.google.android.wearable.intent.extra.";
        return new Intent("com.google.android.wearable.intent.action.REMOTE_INTENT").setPackage(companion)
            .putExtra(extra + "INTENT", page).putExtra(extra + "RESULT_RECEIVER", back).putExtra(extra + "NODE_ID", node);
    }
}
