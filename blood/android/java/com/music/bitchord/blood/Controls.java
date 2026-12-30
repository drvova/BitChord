package com.music.bitchord.blood;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.media.session.MediaSession;
import android.media.session.PlaybackState;
import android.os.Bundle;

/** What the lock screen, headsets and a car press. The playing song's service and a car's share it, and it lasts as long as either. */
final class Controls extends MediaSession.Callback {
    static final String LIKE = "like", SHUFFLE = "shuffle", REPEAT = "repeat", RADIO = "radio";

    private static MediaSession session;
    private static int holders;

    static MediaSession hold(Context c) {
        if (holders++ == 0) {
            Context app = c.getApplicationContext();
            session = new MediaSession(app, "BitChord");
            session.setCallback(new Controls());
            session.setSessionActivity(PendingIntent.getActivity(app, 0, new Intent(app, MainActivity.class), PendingIntent.FLAG_IMMUTABLE));
            session.setActive(true);
        }
        return session;
    }

    static void letGo() {
        if (holders == 0 || --holders > 0) return;
        session.release();
        session = null;
    }

    private static void order(int order, double value) {
        if (MainActivity.on != null) { MainActivity.on.order(order, value); return; }
        // Only the app can play, and Android lets nothing but the listener open it.
        if (session != null) session.setPlaybackState(new PlaybackState.Builder().setActions(PlaybackState.ACTION_PLAY)
            .setState(PlaybackState.STATE_ERROR, 0, 0).setErrorMessage(CarService.CLOSED).build());
    }

    /** Has the app play the row `id` of a car's list. */
    private static void pick(String id) {
        if (MainActivity.on == null) order(MainActivity.PLAY, 0); else CarService.play(id);
    }

    @Override public void onPlay() { order(MainActivity.PLAY, 0); }
    @Override public void onPause() { PlaybackService.stays(); order(MainActivity.PAUSE, 0); }
    @Override public void onStop() { PlaybackService.stays(); order(MainActivity.PAUSE, 0); }
    @Override public void onSkipToNext() { order(MainActivity.NEXT, 0); }
    @Override public void onSkipToPrevious() { order(MainActivity.BACK, 0); }
    @Override public void onSeekTo(long ms) { order(MainActivity.SEEK, ms / 1000.0); }
    @Override public void onSkipToQueueItem(long at) { order(MainActivity.JUMP, at); }
    @Override public void onPlayFromMediaId(String id, Bundle more) { if (id != null) pick(id); }
    /** "Play so and so", said to the car or the phone. */
    @Override public void onPlayFromSearch(String text, Bundle more) { pick("say|" + (text == null ? "" : text)); }
    @Override public void onCustomAction(String what, Bundle more) {
        switch (what) {
            case LIKE: order(MainActivity.LIKE, 0); break;
            case SHUFFLE: order(MainActivity.SHUFFLE, 0); break;
            case REPEAT: order(MainActivity.REPEAT, 0); break;
            case RADIO: order(MainActivity.RADIO, 0); break;
            default:
        }
    }
}
