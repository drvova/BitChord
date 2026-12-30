package com.music.bitchord.blood;

import android.app.Activity;
import android.app.KeyguardManager;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Outline;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.hardware.camera2.CameraAccessException;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.text.TextUtils;
import android.text.format.DateFormat;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewOutlineProvider;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.ImageButton;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.SeekBar;
import android.widget.TextClock;
import android.widget.TextView;
import java.util.Locale;

/** The song over the lock screen: a clock, the cover, and what stops, skips and seeks. A swipe up goes on to the phone's own lock. See Lock. */
public final class LockActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private final Runnable look = this::look;
    private ImageView back, cover, toggle, like;
    private TextView title, artist, gone, left;
    private SeekBar bar;
    private View stage;
    private ImageButton torch;
    private boolean holding, lit;
    private Bitmap shown;
    private String lamp;
    private float from = -1, fromX;

    private final CameraManager.TorchCallback flame = new CameraManager.TorchCallback() {
        @Override public void onTorchModeChanged(String id, boolean on) {
            if (!id.equals(lamp)) return;
            lit = on;
            if (torch != null) glow(torch, on);
        }
    };

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        setShowWhenLocked(true);
        MainActivity.Card card = MainActivity.on == null ? null : MainActivity.Card.read();
        // Unlocked again before this was here.
        if (card == null || !Lock.locked(this)) { finish(); return; }
        Lock.on = this;
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_LAYOUT_NO_LIMITS);
        if (card.lock(4)) getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        build(card);
        setContentView(stage);
    }
    @Override protected void onStart() {
        super.onStart();
        // The phone was unlocked some other way.
        if (!Lock.locked(this)) { leave(); return; }
        if (stage != null) look();
    }
    @Override protected void onStop() { handler.removeCallbacks(look); super.onStop(); }
    @Override protected void onDestroy() {
        handler.removeCallbacks(look);
        if (lamp != null) getSystemService(CameraManager.class).unregisterTorchCallback(flame);
        if (Lock.on == this) Lock.on = null;
        super.onDestroy();
    }
    @Override public void onBackPressed() { aside(); }

    /** The phone's own lock screen, until the phone was unlocked once. */
    private void aside() { Lock.away = true; leave(); }
    @SuppressWarnings("deprecation") // What replaced it needs Android 14.
    void leave() { if (!isFinishing()) { finish(); overridePendingTransition(0, 0); } }

    private int dp(float n) { return Math.round(n * getResources().getDisplayMetrics().density); }
    private TextView text(float size, String cut, int ink) {
        TextView t = new TextView(this);
        dress(t, size, cut, ink);
        t.setSingleLine();
        t.setEllipsize(TextUtils.TruncateAt.END);
        return t;
    }
    private void dress(TextView t, float size, String cut, int ink) {
        t.setTextSize(TypedValue.COMPLEX_UNIT_DIP, size);
        t.setTextColor(ink);
        t.setIncludeFontPadding(false);
        try { t.setTypeface(Typeface.createFromAsset(getAssets(), "fonts/sf_pro_display_" + cut + ".otf")); } catch (RuntimeException e) { t.setTypeface(Typeface.DEFAULT_BOLD); }
    }
    private static LinearLayout.LayoutParams size(int w, int h) { return new LinearLayout.LayoutParams(w, h); }
    private ImageButton button(int picture, String says, int side, float pad, Runnable does) {
        ImageButton b = new ImageButton(this);
        b.setImageResource(picture);
        b.setContentDescription(says);
        b.setBackground(null);
        b.setScaleType(ImageView.ScaleType.FIT_CENTER);
        b.setPadding(dp(pad), dp(pad), dp(pad), dp(pad));
        b.setOnClickListener(v -> does.run());
        b.setLayoutParams(size(dp(side), dp(side)));
        return b;
    }
    private void order(int what, double value) { if (MainActivity.on != null) MainActivity.on.order(what, value); look(); }
    private static void glow(ImageButton b, boolean on) {
        GradientDrawable round = new GradientDrawable();
        round.setShape(GradientDrawable.OVAL);
        round.setColor(on ? Color.WHITE : 0x66202020);
        b.setBackground(round);
        b.setColorFilter(on ? Color.BLACK : Color.WHITE);
    }

    private void build(MainActivity.Card card) {
        FrameLayout all = new FrameLayout(this) {
            // A swipe up that begins anywhere but on the bar.
            @Override public boolean onInterceptTouchEvent(MotionEvent e) {
                if (e.getActionMasked() == MotionEvent.ACTION_DOWN) { from = e.getRawY(); fromX = e.getRawX(); }
                return e.getActionMasked() == MotionEvent.ACTION_MOVE && !holding && from >= 0 && from - e.getRawY() > dp(24) && from - e.getRawY() > Math.abs(fromX - e.getRawX());
            }
            @Override public boolean onTouchEvent(MotionEvent e) {
                float up = Math.max(0, from - e.getRawY());
                if (e.getActionMasked() == MotionEvent.ACTION_MOVE) { getChildAt(1).setTranslationY(-up); getChildAt(1).setAlpha(Math.max(0.2f, 1 - up / getHeight())); }
                if (e.getActionMasked() == MotionEvent.ACTION_UP || e.getActionMasked() == MotionEvent.ACTION_CANCEL) {
                    if (up > getHeight() / 6f && e.getActionMasked() == MotionEvent.ACTION_UP) unlock(false); else settle();
                }
                return true;
            }
        };
        all.setBackgroundColor(Color.BLACK);
        back = new ImageView(this);
        back.setScaleType(ImageView.ScaleType.CENTER_CROP);
        back.setColorFilter(0x73000000);
        all.addView(back, new FrameLayout.LayoutParams(-1, -1));

        LinearLayout column = new LinearLayout(this);
        column.setOrientation(LinearLayout.VERTICAL);
        column.setGravity(Gravity.CENTER_HORIZONTAL);
        column.setPadding(dp(26), dp(56), dp(26), dp(30));
        all.addView(column, new FrameLayout.LayoutParams(-1, -1));

        boolean large = card.lock(2);
        TextClock day = new TextClock(this), hour = new TextClock(this);
        String pattern = DateFormat.getBestDateTimePattern(Locale.getDefault(), "EEEMMMd");
        day.setFormat12Hour(pattern);
        day.setFormat24Hour(pattern);
        hour.setFormat12Hour("h:mm");
        hour.setFormat24Hour("H:mm");
        dress(day, large ? 21 : 23, "semibold", 0xD9FFFFFF);
        dress(hour, large ? 88 : 23, "bold", 0xF2FFFFFF);
        LinearLayout clock = new LinearLayout(this);
        clock.setOrientation(large ? LinearLayout.VERTICAL : LinearLayout.HORIZONTAL);
        clock.setGravity(Gravity.CENTER);
        clock.addView(large ? day : hour, size(-2, -2));
        LinearLayout.LayoutParams second = size(-2, -2);
        if (large) second.topMargin = dp(4); else second.leftMargin = dp(18);
        clock.addView(large ? hour : day, second);
        column.addView(clock, size(-1, -2));

        // The cover takes what room there is.
        FrameLayout frame = new FrameLayout(this);
        cover = new ImageView(this) {
            @Override protected void onMeasure(int w, int h) {
                int side = Math.min(View.MeasureSpec.getSize(w), View.MeasureSpec.getSize(h));
                setMeasuredDimension(side, side);
            }
        };
        cover.setScaleType(ImageView.ScaleType.CENTER_CROP);
        cover.setClipToOutline(true);
        cover.setOutlineProvider(new ViewOutlineProvider() {
            @Override public void getOutline(View v, Outline o) { o.setRoundRect(0, 0, v.getWidth(), v.getHeight(), dp(16)); }
        });
        cover.setBackgroundColor(0x33FFFFFF);
        frame.addView(cover, new FrameLayout.LayoutParams(-1, -1, Gravity.CENTER));
        LinearLayout.LayoutParams rest = new LinearLayout.LayoutParams(-1, 0, 1);
        rest.topMargin = rest.bottomMargin = dp(22);
        column.addView(frame, rest);

        LinearLayout name = new LinearLayout(this), lines = new LinearLayout(this);
        name.setGravity(Gravity.CENTER_VERTICAL);
        lines.setOrientation(LinearLayout.VERTICAL);
        title = text(20, "semibold", Color.WHITE);
        artist = text(17, "regular", 0xB3FFFFFF);
        lines.addView(title);
        LinearLayout.LayoutParams under = size(-2, -2);
        under.topMargin = dp(4);
        lines.addView(artist, under);
        name.addView(lines, new LinearLayout.LayoutParams(0, -2, 1));
        like = button(R.drawable.ic_notification_star, "Like", 44, 10, () -> order(MainActivity.LIKE, 0));
        name.addView(like);
        column.addView(name, size(-1, -2));

        bar = new SeekBar(this);
        bar.setMax(1000);
        bar.setSplitTrack(false);
        bar.getProgressDrawable().setTint(Color.WHITE);
        bar.getThumb().setTint(Color.WHITE);
        bar.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar b, int at, boolean mine) { }
            @Override public void onStartTrackingTouch(SeekBar b) { holding = true; }
            @Override public void onStopTrackingTouch(SeekBar b) {
                holding = false;
                MainActivity.Card now = MainActivity.on == null ? null : MainActivity.Card.read();
                if (now != null && !now.live()) order(MainActivity.SEEK, now.duration / 1000.0 * b.getProgress() / 1000);
            }
        });
        LinearLayout.LayoutParams wide = size(-1, -2);
        wide.topMargin = dp(12);
        wide.leftMargin = wide.rightMargin = -dp(14);
        column.addView(bar, wide);
        LinearLayout times = new LinearLayout(this);
        gone = text(12, "medium", 0xB3FFFFFF);
        left = text(12, "medium", 0xB3FFFFFF);
        left.setGravity(Gravity.END);
        times.addView(gone, new LinearLayout.LayoutParams(0, -2, 1));
        times.addView(left, new LinearLayout.LayoutParams(0, -2, 1));
        column.addView(times, size(-1, -2));

        LinearLayout row = new LinearLayout(this);
        row.setGravity(Gravity.CENTER);
        row.addView(button(R.drawable.ic_widget_previous, "Back", 72, 18, () -> order(MainActivity.BACK, 0)));
        LinearLayout.LayoutParams middle = size(dp(84), dp(84));
        middle.leftMargin = middle.rightMargin = dp(20);
        toggle = button(R.drawable.ic_widget_play, "Play or pause", 84, 16, () -> MainActivity.press("toggle"));
        row.addView(toggle, middle);
        row.addView(button(R.drawable.ic_widget_next, "Next", 72, 18, () -> order(MainActivity.NEXT, 0)));
        column.addView(row, size(-1, -2));

        if (card.lock(3)) {
            LinearLayout quick = new LinearLayout(this);
            lamp = lamp();
            View gap = new View(this);
            if (lamp != null) {
                torch = button(R.drawable.ic_lock_torch, "Flashlight", 52, 14, this::light);
                glow(torch, false);
                quick.addView(torch);
                getSystemService(CameraManager.class).registerTorchCallback(flame, handler);
            }
            quick.addView(gap, new LinearLayout.LayoutParams(0, 1, 1));
            ImageButton open = button(R.drawable.ic_notification_logo, "Open BitChord", 52, 14, () -> unlock(true));
            glow(open, false);
            quick.addView(open);
            LinearLayout.LayoutParams low = size(-1, -2);
            low.topMargin = dp(14);
            column.addView(quick, low);
        }
        stage = all;
    }

    /** Brings everything up to date, twice a second. */
    private void look() {
        handler.removeCallbacks(look);
        MainActivity.Card card = MainActivity.on == null ? null : MainActivity.Card.read();
        // Nothing to show any more, or it was switched off.
        if (card == null || !card.lock(0)) { leave(); return; }
        handler.postDelayed(look, 500);
        if (!card.title.contentEquals(title.getText())) title.setText(card.title);
        if (!card.artist.contentEquals(artist.getText())) artist.setText(card.artist);
        toggle.setImageResource(card.playing() ? R.drawable.ic_widget_pause : R.drawable.ic_widget_play);
        like.setImageResource(card.liked() ? R.drawable.ic_notification_star_filled : R.drawable.ic_notification_star);
        boolean known = !card.live() && card.duration > 0;
        bar.setEnabled(known);
        if (!holding) bar.setProgress(known ? (int) Math.min(1000, card.position * 1000 / card.duration) : 0);
        gone.setText(known ? time(card.position) : "");
        left.setText(known ? "-" + time(Math.max(0, card.duration - card.position)) : "");
        Bitmap art = PlaybackService.on == null ? null : PlaybackService.on.cover(card);
        if (art == shown) return;
        shown = art;
        cover.setImageBitmap(art);
        // So small that stretching it blurs it.
        back.setImageBitmap(art == null ? null : soft(art));
    }
    static String time(long ms) { long s = ms / 1000; return s / 60 + ":" + (s % 60 < 10 ? "0" : "") + s % 60; }
    private static Bitmap soft(Bitmap art) {
        Bitmap small = Bitmap.createScaledBitmap(art, 6, 6, true);
        return Bitmap.createScaledBitmap(small, 96, 96, true);
    }

    private void settle() {
        View c = ((FrameLayout) stage).getChildAt(1);
        c.animate().translationY(0).alpha(1).setDuration(180).start();
    }
    /** Has the phone ask for its PIN or a finger, and then, if `open`, shows the app. */
    private void unlock(boolean open) {
        getSystemService(KeyguardManager.class).requestDismissKeyguard(this, new KeyguardManager.KeyguardDismissCallback() {
            @Override public void onDismissSucceeded() { if (open) app(); leave(); }
            @Override public void onDismissCancelled() { settle(); }
            // Some makers' lock screens can't be asked. Theirs is under this one.
            @Override public void onDismissError() { if (open) app(); aside(); }
        });
    }
    private void app() { startActivity(new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)); }

    private String lamp() {
        try {
            CameraManager all = getSystemService(CameraManager.class);
            for (String id : all.getCameraIdList()) {
                CameraCharacteristics c = all.getCameraCharacteristics(id);
                Integer way = c.get(CameraCharacteristics.LENS_FACING);
                if (Boolean.TRUE.equals(c.get(CameraCharacteristics.FLASH_INFO_AVAILABLE)) && way != null && way == CameraCharacteristics.LENS_FACING_BACK) return id;
            }
        } catch (CameraAccessException | RuntimeException e) { /* No flashlight then. */ }
        return null;
    }
    private void light() {
        // Another app may have the camera.
        try { getSystemService(CameraManager.class).setTorchMode(lamp, !lit); } catch (CameraAccessException | RuntimeException e) { glow(torch, lit); }
    }
}
