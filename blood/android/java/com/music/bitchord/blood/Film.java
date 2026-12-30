package com.music.bitchord.blood;

import android.graphics.ImageFormat;
import android.graphics.Rect;
import android.media.Image;
import android.media.MediaCodec;
import android.media.MediaCodecInfo;
import android.media.MediaExtractor;
import android.media.MediaFormat;
import java.io.IOException;
import java.nio.ByteBuffer;

/**
 * Rolls a short film for a moving cover, over and over, without its sound: `audio/film.h` says how the
 * window gets the pictures. The window draws everything itself, so they come as memory, not as a surface.
 * Without a path it is a music video, which comes in pieces and keeps the song's time.
 */
final class Film extends Thread {
    private static final long WAIT_US = 10_000;
    /** More pictures a second than this are left out. */
    private static final long MOST_US = 1_000_000 / 31;

    private final int id;
    private final String path;
    private MediaExtractor from;
    private MediaCodec codec;
    private MediaFormat shape;
    // Where this round's times start, in the film's and in ours, and the last one and how far apart they are.
    private long first = -1, round, last, before, apart = 100_000;
    private boolean some;
    private final boolean clip;

    Film(int id, String path) {
        super("film");
        this.id = id;
        this.path = path;
        clip = path.isEmpty();
    }

    @Override
    public void run() {
        boolean lost = false;
        try {
            roll();
        } catch (IOException | RuntimeException e) {
            // A file or a decoder that doesn't work: the still cover stays.
            lost = true;
        }
        if (codec != null) codec.release();
        if (from != null) from.release();
        MainActivity.filmEnd(id, lost);
    }

    /** Opens the file at its start. A new one each time, because films in fragments can't be wound back. */
    private MediaFormat open() throws IOException { return open(path); }
    private MediaFormat open(String path) throws IOException {
        if (from != null) from.release();
        from = new MediaExtractor();
        from.setDataSource(path);
        for (int i = 0; i < from.getTrackCount(); i++) {
            MediaFormat f = from.getTrackFormat(i);
            String mime = f.getString(MediaFormat.KEY_MIME);
            if (mime == null || !mime.startsWith("video/")) continue;
            from.selectTrack(i);
            return f;
        }
        throw new IOException("no pictures");
    }

    /** Goes on to the clip's next piece: null when it isn't here yet. The song's times in microseconds, from `round` on. */
    private MediaFormat next() throws IOException {
        long[] at = new long[1];
        String next = MainActivity.clipNext(id, at);
        if (next == null) return null;
        round = at[0] * 1000;
        first = -1;
        return open(next);
    }

    private void roll() throws IOException {
        MediaFormat f = clip ? null : open();
        while (f == null) {
            if (MainActivity.filmWanted(id) < 0) return;
            f = next();
            if (f == null) pause(20_000);
        }
        f.setInteger(MediaFormat.KEY_COLOR_FORMAT, MediaCodecInfo.CodecCapabilities.COLOR_FormatYUV420Flexible);
        codec = MediaCodec.createDecoderByType(f.getString(MediaFormat.KEY_MIME));
        codec.configure(f, null, null, 0);
        codec.start();
        shape = codec.getOutputFormat();
        MediaCodec.BufferInfo info = new MediaCodec.BufferInfo();
        // When the film's time was 0, and the time of the last picture that was shown.
        long start = -1, shown = -1;
        int want;
        while ((want = MainActivity.filmWanted(id)) >= 0) {
            if (want == 0) {
                pause(30_000);
                start = -1;
                continue;
            }
            feed();
            int at = codec.dequeueOutputBuffer(info, WAIT_US);
            if (at == MediaCodec.INFO_OUTPUT_FORMAT_CHANGED) shape = codec.getOutputFormat();
            if (at < 0) continue;
            long time = info.presentationTimeUs;
            if (info.size > 0 && (shown < 0 || time - shown >= MOST_US)) {
                if (clip) {
                    shown = time;
                    int when = MainActivity.clipWhen(id, time / 1000);
                    if (when > 0) try (Image image = codec.getOutputImage(at)) {
                        if (!show(image, 33)) throw new IOException("not a picture that can be read");
                    }
                    codec.releaseOutputBuffer(at, false);
                    if (when < 0) return;
                    continue;
                }
                long now = System.nanoTime() / 1000;
                // One that is far behind, or the first, moves all that follow.
                if (start < 0 || now - start - time > 100_000) start = now - time;
                pause(start + time - now);
                long next = shown < 0 ? apart : Math.min(time - shown, 100_000);
                shown = time;
                try (Image image = codec.getOutputImage(at)) {
                    if (!show(image, next / 1000)) throw new IOException("not a picture that can be read");
                }
            }
            codec.releaseOutputBuffer(at, false);
        }
    }

    /** Gives the decoder what it has room for. */
    private void feed() throws IOException {
        if (clip && from == null && next() == null) return;
        for (int at; (at = codec.dequeueInputBuffer(0)) >= 0; ) {
            ByteBuffer to = codec.getInputBuffer(at);
            int size = from.readSampleData(to, 0);
            if (size < 0 && clip) {
                // Its next piece may still be on the way. The room that was taken for it is given back empty.
                if (next() == null) { from.release(); from = null; codec.queueInputBuffer(at, 0, 0, 0, 0); return; }
                size = from.readSampleData(to, 0);
                if (size < 0) throw new IOException("nothing in it");
            }
            if (size < 0) {
                if (!some) throw new IOException("nothing in it");
                some = false;
                round = last + apart;
                first = -1;
                open();
                size = from.readSampleData(to, 0);
                if (size < 0) throw new IOException("nothing in it");
            }
            long time = from.getSampleTime();
            if (first < 0) first = time;
            time = Math.max(round + time - first, 0);
            // They come in the decoder's order, so only the smallest step is from one picture to the next.
            long step = Math.abs(time - before);
            if (some && step > 1000 && step < apart) apart = step;
            before = time;
            last = Math.max(last, time);
            some = true;
            codec.queueInputBuffer(at, 0, size, time, 0);
            from.advance();
        }
    }

    private boolean show(Image image, long next) {
        if (image == null || image.getFormat() != ImageFormat.YUV_420_888) return false;
        Image.Plane[] p = image.getPlanes();
        Rect seen = image.getCropRect();
        int standard = number(MediaFormat.KEY_COLOR_STANDARD), range = number(MediaFormat.KEY_COLOR_RANGE);
        boolean sd = standard == MediaFormat.COLOR_STANDARD_BT601_NTSC || standard == MediaFormat.COLOR_STANDARD_BT601_PAL;
        int[] as = { p[0].getRowStride(), p[0].getPixelStride(), p[1].getRowStride(), p[1].getPixelStride(), p[2].getRowStride(), p[2].getPixelStride(),
            seen.left, seen.top, seen.width(), seen.height(), sd ? 1 : 0, range == MediaFormat.COLOR_RANGE_FULL ? 1 : 0 };
        return MainActivity.filmPicture(id, p[0].getBuffer().slice(), p[1].getBuffer().slice(), p[2].getBuffer().slice(), as, next);
    }

    private int number(String key) {
        return shape != null && shape.containsKey(key) ? shape.getInteger(key) : 0;
    }

    private static void pause(long us) {
        if (us <= 0) return;
        try {
            Thread.sleep(us / 1000, (int) (us % 1000) * 1000);
        } catch (InterruptedException e) {
            // Nobody interrupts it.
        }
    }
}
