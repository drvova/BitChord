package com.music.bitchord.blood;

import android.os.Handler;
import android.os.Looper;
import com.google.android.gms.wearable.ChannelClient;
import com.google.android.gms.wearable.MessageEvent;
import com.google.android.gms.wearable.WearableListenerService;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/** Play services brings the watch's messages here, on a thread of their own. */
public final class WatchService extends WearableListenerService {
    private static final String COMMAND = "/bitchord/command/";

    @Override public void onMessageReceived(MessageEvent e) {
        if (!e.getPath().startsWith(COMMAND)) return;
        String what = e.getPath().substring(COMMAND.length());
        String value = e.getData() == null ? "" : new String(e.getData(), StandardCharsets.UTF_8);
        byte[] raw = e.getData();
        String from = e.getSourceNodeId();
        CountDownLatch done = new CountDownLatch(1);
        new Handler(Looper.getMainLooper()).post(() -> { try {
            if (what.equals("speaker_status")) Wrist.status(this, from, raw); else Watch.command(this, what, value);
        } finally { done.countDown(); } });
        // The app may be frozen again as soon as this returns.
        try { done.await(5, TimeUnit.SECONDS); } catch (InterruptedException x) { Thread.currentThread().interrupt(); }
    }

    /** The watch reads a song. */
    @Override public void onChannelOpened(ChannelClient.Channel channel) {
        if (channel.getPath().equals("/bitchord/stream")) Songs.serve(getApplicationContext(), channel);
    }
}
