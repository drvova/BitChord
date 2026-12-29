package com.music.bitchord.blood;

import android.annotation.TargetApi;
import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioMixerAttributes;
import android.media.AudioTrack;
import android.os.Process;
import android.os.SystemClock;
import java.nio.ByteBuffer;

/**
 * Android 14's way to a USB DAC with no mixer in between: the system opens it at a song's own rate and depth, and
 * neither resamples nor turns the sound down. As the Kotlin app's MixerTransport. audio/exact.h decides when, through
 * dac.h: all of it on the main thread but `run`.
 */
@TargetApi(34)
final class Dac implements Runnable {
    /** As in audio/exact.h. */
    static final int BUSY = 1, UNFIT = 2, FAILED = 3;
    /** How often to look whether the sound still goes to the DAC as it is, and how long it may take to get there. */
    private static final long LOOK = 250, PATIENCE = 1000;

    static final AudioAttributes MUSIC = new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_MEDIA).setContentType(AudioAttributes.CONTENT_TYPE_MUSIC).build();

    /** The one that is open, if any. */
    private static Dac on;

    private final AudioManager audio;
    private final AudioDeviceInfo device;
    private final AudioMixerAttributes way;
    private final AudioTrack track;
    private final int bits;
    private final Thread thread = new Thread(this, "dac");
    private volatile boolean over;

    private Dac(AudioManager audio, AudioDeviceInfo device, AudioMixerAttributes way, AudioTrack track) {
        this.audio = audio;
        this.device = device;
        this.way = way;
        this.track = track;
        bits = bits(way.getFormat().getEncoding());
    }

    static int bits(int encoding) {
        switch (encoding) {
            case AudioFormat.ENCODING_PCM_16BIT: return 16;
            case AudioFormat.ENCODING_PCM_24BIT_PACKED: return 24;
            case AudioFormat.ENCODING_PCM_32BIT: return 32;
            default: return 0;
        }
    }

    private static AudioDeviceInfo find(AudioManager audio) {
        for (AudioDeviceInfo d : audio.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
            if (d.getType() == AudioDeviceInfo.TYPE_USB_DEVICE || d.getType() == AudioDeviceInfo.TYPE_USB_HEADSET) return d;
        }
        return null;
    }

    /** What the DAC there is calls itself, or null. */
    static String name(Context c) {
        AudioDeviceInfo d = find(c.getSystemService(AudioManager.class));
        if (d == null) return null;
        String name = d.getProductName() == null ? "" : d.getProductName().toString().trim();
        return name.isEmpty() ? "USB DAC" : name;
    }

    /**
     * The way to open it for two sides at just this rate, with as few bits as hold the song's. For 0, a song without
     * bits of its own, 24 do, or the most below. Null when there is none.
     */
    static AudioMixerAttributes pick(Iterable<AudioMixerAttributes> all, int rate, int bits) {
        AudioMixerAttributes best = null;
        int least = 0;
        for (AudioMixerAttributes a : all) {
            AudioFormat f = a.getFormat();
            int has = bits(f.getEncoding());
            if (a.getMixerBehavior() != AudioMixerAttributes.MIXER_BEHAVIOR_BIT_PERFECT || f.getSampleRate() != rate || f.getChannelMask() != AudioFormat.CHANNEL_OUT_STEREO || has == 0 || has < bits) continue;
            // 24, 32, 16.
            int rank = bits == 0 && has == 16 ? 64 : has;
            if (best == null || rank < least) { best = a; least = rank; }
        }
        return best;
    }

    /** Opens it and has it pull. What it was opened with: its bits, and the frames on their way over those. Or, less than 0, why not. */
    static long open(Context c, int rate, int bits) {
        close();
        AudioManager audio = c.getSystemService(AudioManager.class);
        AudioDeviceInfo device = find(audio);
        if (device == null) return -FAILED;
        AudioTrack track = null;
        boolean asked = false;
        try {
            AudioMixerAttributes way = pick(audio.getSupportedMixerAttributes(device), rate, bits);
            if (way == null) return -UNFIT;
            asked = audio.setPreferredMixerAttributes(MUSIC, device, way);
            if (!asked) return -FAILED;
            AudioFormat f = way.getFormat();
            int least = AudioTrack.getMinBufferSize(rate, AudioFormat.CHANNEL_OUT_STEREO, f.getEncoding());
            if (least > 0) {
                track = new AudioTrack.Builder().setAudioAttributes(MUSIC).setAudioFormat(f).setTransferMode(AudioTrack.MODE_STREAM)
                    .setBufferSizeInBytes(Math.max(least * 2, rate / 5 * 2 * bits(f.getEncoding()) / 8)).build();
                if (track.getState() == AudioTrack.STATE_INITIALIZED && track.setPreferredDevice(device) && track.getSampleRate() == rate
                    && track.getAudioFormat() == f.getEncoding() && track.getChannelCount() == 2) {
                    track.setVolume(1f);
                    on = new Dac(audio, device, way, track);
                    on.thread.start();
                    // What is in the buffer, and what the system holds after it.
                    return (long) (track.getBufferSizeInFrames() + rate / 5) << 8 | on.bits;
                }
            }
        } catch (RuntimeException e) {
            // Whatever a phone's maker made of it: the song goes the usual way then.
        }
        if (track != null) track.release();
        if (asked) forget(audio, device);
        return -FAILED;
    }

    private static void forget(AudioManager audio, AudioDeviceInfo device) {
        // It throws when the DAC is gone, and then there is nothing to forget.
        try { audio.clearPreferredMixerAttributes(MUSIC, device); } catch (RuntimeException e) { }
    }

    static void close() {
        Dac d = on;
        if (d == null) return;
        on = null;
        d.over = true;
        boolean cut = false;
        while (true) {
            try { d.thread.join(); break; } catch (InterruptedException e) { cut = true; }
        }
        if (cut) Thread.currentThread().interrupt();
        try { d.track.pause(); d.track.flush(); } catch (IllegalStateException e) { }
        d.track.release();
        forget(d.audio, d.device);
    }

    /** The sound goes to the DAC, and the way that was asked for still holds: any app, or the system, can change that. */
    private boolean straight() {
        AudioDeviceInfo to = track.getRoutedDevice();
        return to != null && to.getId() == device.getId() && way.equals(audio.getPreferredMixerAttributes(MUSIC, device));
    }

    @Override public void run() {
        Process.setThreadPriority(Process.THREAD_PRIORITY_URGENT_AUDIO);
        boolean fine = false;
        try { fine = feed(); } catch (RuntimeException e) { }
        if (!fine && !over) MainActivity.lost();
    }

    /** Writes until it is closed, or false. */
    private boolean feed() {
        int frame = 2 * bits / 8, some = Math.max(track.getSampleRate() / 100, 1);
        ByteBuffer piece = ByteBuffer.allocateDirect(some * frame);
        piece.limit(0);
        track.play();
        boolean there = false;
        long started = SystemClock.elapsedRealtime(), looked = 0;
        while (!over) {
            long now = SystemClock.elapsedRealtime();
            if (!there || now - looked >= LOOK) {
                looked = now;
                boolean is = straight();
                if (!is && (there || now - started > PATIENCE)) return false;
                there = is;
            }
            if (!piece.hasRemaining()) {
                piece.clear();
                // Not a sample of the song before it is sure where that goes.
                if (there) MainActivity.pull(piece, some, bits);
                else for (int i = 0; i < piece.capacity(); i++) piece.put(i, (byte) 0);
            }
            int put = track.write(piece, piece.remaining(), AudioTrack.WRITE_NON_BLOCKING);
            if (put < 0) return false;
            if (piece.hasRemaining()) SystemClock.sleep(5);
        }
        return true;
    }
}
