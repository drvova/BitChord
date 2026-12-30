package com.music.bitchord.blood;

import android.content.Context;
import android.media.AudioAttributes;
import android.os.Build;
import android.os.VibrationAttributes;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.provider.Settings;
import android.util.Log;

/** The phone's motor: a few short beats for each kind of thing that happens, as good as the motor can. */
final class Buzz {
    // The three beats: how long a plain motor runs for them, and how strongly.
    private static final int TICK = 0, LOW = 1, CLICK = 2;
    private static final int[] LASTS = {8, 10, 14}, STRONG = {110, 95, 210};
    private static final int[] PARTS = {VibrationEffect.Composition.PRIMITIVE_TICK, VibrationEffect.Composition.PRIMITIVE_LOW_TICK, VibrationEffect.Composition.PRIMITIVE_CLICK};

    /** For each `Feel` of app/feel.blood, from 1 on: a beat, how much of it in percent, and how many milliseconds after the one before. */
    private static final int[][] RHYTHMS = {
        {},
        {TICK, 35, 0},
        {CLICK, 50, 0},
        {TICK, 40, 0, CLICK, 75, 18},
        {TICK, 40, 0, CLICK, 90, 14},
        {CLICK, 75, 0, TICK, 30, 14},
        {TICK, 40, 0, TICK, 55, 16, CLICK, 70, 16},
        {CLICK, 70, 0, TICK, 55, 16, TICK, 40, 16},
        {LOW, 50, 0, CLICK, 85, 22},
        {CLICK, 85, 0, LOW, 40, 22},
        {CLICK, 100, 0, LOW, 60, 24},
    };
    private static final VibrationEffect[] made = new VibrationEffect[RHYTHMS.length];
    private static Vibrator motor;

    @SuppressWarnings("deprecation") // What replaced the setting and the service can't be asked on Android 9.
    static void play(Context app, int how) {
        if (how < 1 || how >= RHYTHMS.length) return;
        try {
            if (motor == null) motor = (Vibrator) app.getApplicationContext().getSystemService(Context.VIBRATOR_SERVICE);
            if (motor == null || !motor.hasVibrator()) return;
            if (Settings.System.getInt(app.getContentResolver(), Settings.System.HAPTIC_FEEDBACK_ENABLED, 1) == 0) return;
            if (made[how] == null) made[how] = make(RHYTHMS[how]);
            if (Build.VERSION.SDK_INT >= 33) motor.vibrate(made[how], VibrationAttributes.createForUsage(VibrationAttributes.USAGE_TOUCH));
            else motor.vibrate(made[how], new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_ASSISTANCE_SONIFICATION).setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION).build());
        } catch (RuntimeException e) {
            // Some makers' phones refuse it. Nothing depends on it.
            Log.w("BitChord", "no vibration", e);
        }
    }

    private static VibrationEffect make(int[] beats) {
        if (Build.VERSION.SDK_INT >= 31 && motor.areAllPrimitivesSupported(PARTS)) {
            VibrationEffect.Composition all = VibrationEffect.startComposition();
            for (int i = 0; i < beats.length; i += 3) all.addPrimitive(PARTS[beats[i]], beats[i + 1] / 100f, beats[i + 2]);
            return all.compose();
        }
        return motor.hasAmplitudeControl() ? wave(beats) : plain(beats);
    }

    /** The same beats on a motor that can run at any strength. */
    static VibrationEffect wave(int[] beats) {
        long[] times = new long[beats.length / 3 * 2];
        int[] strengths = new int[times.length];
        for (int i = 0; i < beats.length / 3; i++) {
            int beat = beats[i * 3];
            times[i * 2] = beats[i * 3 + 2];
            times[i * 2 + 1] = LASTS[beat];
            strengths[i * 2 + 1] = Math.max(1, STRONG[beat] * beats[i * 3 + 1] / 100);
        }
        return VibrationEffect.createWaveform(times, strengths, -1);
    }

    /** And on one that is only on or off. It needs longer to turn at all, so of three beats the middle one is left out. */
    private static VibrationEffect plain(int[] beats) {
        int n = beats.length / 3, kept = Math.min(n, 2);
        long[] times = new long[kept * 2];
        for (int i = 0; i < kept; i++) {
            int at = i == 0 ? 0 : (n - 1) * 3;
            times[i * 2] = i == 0 ? 0 : Math.max(20, beats[at + 2]);
            times[i * 2 + 1] = Math.min(40, Math.max(18, LASTS[beats[at]] * 5L * (60 + 40 * beats[at + 1] / 100) / 200));
        }
        return VibrationEffect.createWaveform(times, -1);
    }
}
