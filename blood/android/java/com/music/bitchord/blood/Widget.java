package com.music.bitchord.blood;

import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.RectF;
import android.graphics.Shader;
import android.os.Bundle;
import android.widget.RemoteViews;

/**
 * The home screen's widgets, with the Kotlin app's own layouts: a row, and a square with the cover all over it.
 * They show the song that is open here. With none open, every button opens the app.
 */
public class Widget extends AppWidgetProvider {
    public static final class Row extends Widget {}
    public static final class Square extends Widget {}

    /** Longest side of a picture handed over, which the launcher keeps. */
    private static final int MOST = 640;
    private static final int[] BUTTONS = { R.id.widget_like, R.id.widget_previous, R.id.widget_toggle, R.id.widget_next, R.id.widget_shuffle };
    private static final String[] ORDERS = { "like", "previous", "toggle", "next", "shuffle" };

    /** What they show. */
    static MainActivity.Card card;
    private static Bitmap art;
    private static String shown = "";

    /** Brings them and the tile up to date. Called several times a second, with null when nothing is open. */
    static void show(Context c, MainActivity.Card now, Bitmap cover) {
        // A cover that is still on its way comes with the next look.
        String text = now == null ? "" : now.title + "\n" + now.artist + "\n" + (now.bits & 0xF9) + "\n" + (cover == null ? 0 : cover.getGenerationId());
        card = now;
        art = cover;
        if (text.equals(shown)) return;
        shown = text;
        draw(c);
        if (Tile.on != null) Tile.on.draw();
    }

    private static void draw(Context c) {
        AppWidgetManager all = AppWidgetManager.getInstance(c);
        // Televisions have none.
        if (all == null) return;
        draw(c, all, all.getAppWidgetIds(new ComponentName(c, Row.class)), true);
        draw(c, all, all.getAppWidgetIds(new ComponentName(c, Square.class)), false);
    }

    private static void draw(Context c, AppWidgetManager all, int[] ids, boolean row) {
        for (int id : ids) all.updateAppWidget(id, views(c, all.getAppWidgetOptions(id), row));
    }

    @Override public void onUpdate(Context c, AppWidgetManager all, int[] ids) { draw(c, all, ids, this instanceof Row); }

    @Override public void onAppWidgetOptionsChanged(Context c, AppWidgetManager all, int id, Bundle size) {
        draw(c, all, new int[] { id }, this instanceof Row);
    }

    /** A button. Android may have ended the app since it was drawn: then they are drawn anew, and open it. */
    @Override public void onReceive(Context c, Intent i) {
        for (String order : ORDERS) {
            if (!order.equals(i.getAction())) continue;
            if (!MainActivity.press(order)) { shown = ""; card = null; art = null; draw(c); }
            return;
        }
        super.onReceive(c, i);
    }

    static RemoteViews views(Context c, Bundle size, boolean row) {
        RemoteViews v = new RemoteViews(c.getPackageName(), row ? R.layout.widget_media_pill : R.layout.widget_media_compact);
        PendingIntent open = PendingIntent.getActivity(c, 0,
            new Intent(c, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK), PendingIntent.FLAG_IMMUTABLE);
        v.setOnClickPendingIntent(row ? R.id.widget_pill : R.id.widget_root, open);
        boolean playing = card != null && card.playing();
        v.setTextViewText(R.id.widget_title, card == null ? c.getString(R.string.widget_open)
            : row && !card.artist.isEmpty() ? card.title + " - " + card.artist : card.title);
        v.setImageViewResource(R.id.widget_toggle, playing ? R.drawable.ic_widget_pause : R.drawable.ic_widget_play);
        v.setContentDescription(R.id.widget_toggle, c.getString(playing ? R.string.widget_pause : R.string.widget_play));
        for (int i = 0; i < BUTTONS.length; i++) {
            if (!row && (i == 0 || i == 4)) continue;
            boolean can = card != null && (i != 3 || card.hasNext());
            v.setInt(BUTTONS[i], "setImageAlpha", can ? 255 : 90);
            v.setOnClickPendingIntent(BUTTONS[i], card == null ? open : PendingIntent.getBroadcast(c, i,
                new Intent(c, Row.class).setAction(ORDERS[i]), PendingIntent.FLAG_IMMUTABLE));
        }
        if (row) {
            boolean liked = card != null && card.liked(), shuffled = card != null && card.shuffled();
            v.setImageViewResource(R.id.widget_like, liked ? R.drawable.ic_widget_star_filled : R.drawable.ic_widget_star);
            v.setContentDescription(R.id.widget_like, c.getString(liked ? R.string.unlike : R.string.like));
            v.setInt(R.id.widget_shuffle, "setBackgroundResource", shuffled ? R.drawable.widget_toggle_on : R.drawable.widget_transport_button);
            v.setContentDescription(R.id.widget_shuffle, c.getString(shuffled ? R.string.shuffle_on : R.string.shuffle_off));
        }
        if (card == null || art == null) return v;
        // A launcher says how large each is, smallest and largest, for both ways to hold the phone.
        boolean lying = c.getResources().getConfiguration().orientation == Configuration.ORIENTATION_LANDSCAPE;
        int wide = size == null ? 0 : size.getInt(lying ? AppWidgetManager.OPTION_APPWIDGET_MAX_WIDTH : AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH);
        int high = size == null ? 0 : size.getInt(lying ? AppWidgetManager.OPTION_APPWIDGET_MIN_HEIGHT : AppWidgetManager.OPTION_APPWIDGET_MAX_HEIGHT);
        if (wide <= 0) wide = row ? 250 : 150;
        if (high <= 0) high = 150;
        float density = c.getResources().getDisplayMetrics().density;
        if (row) {
            float body = c.getResources().getDimension(R.dimen.widget_pill_height), disc = c.getResources().getDimension(R.dimen.widget_pill_art);
            v.setImageViewBitmap(R.id.widget_art, picture(art, disc, disc, disc / 2, 0));
            v.setImageViewBitmap(R.id.widget_pill_bg, picture(art, wide * density, body, body / 2, body));
            v.setInt(R.id.widget_pill_bg, "setBackgroundResource", 0);
        } else {
            v.setImageViewBitmap(R.id.widget_art, picture(art, wide * density, high * density,
                c.getResources().getDimension(R.dimen.widget_corner_radius), c.getResources().getDimension(R.dimen.widget_band_compact)));
        }
        return v;
    }

    /** The cover cut to a size with round corners, and out of focus and darker in a band of its foot: white words stand on it. */
    static Bitmap picture(Bitmap cover, float w, float h, float round, float band) {
        float less = Math.min(1, MOST / Math.max(w, h));
        w *= less; h *= less; round *= less; band *= less;
        Bitmap out = Bitmap.createBitmap(Math.max(1, Math.round(w)), Math.max(1, Math.round(h)), Bitmap.Config.ARGB_8888);
        Canvas on = new Canvas(out);
        Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.FILTER_BITMAP_FLAG);
        RectF all = new RectF(0, 0, w, h);
        paint.setShader(filled(cover, w, h));
        on.drawRoundRect(all, round, round, paint);
        if (band <= 0) return out;
        // Small and large again is as good as a blur, in steps so that no squares show.
        Bitmap soft = cover;
        for (int side : new int[] { 128, 64, 32, 16, 8, 5, 8, 16, 32, 64 }) soft = Bitmap.createScaledBitmap(soft, side, side, true);
        boolean whole = band >= h;
        on.saveLayer(all, null);
        paint.setShader(filled(soft, w, h));
        on.drawRoundRect(all, round, round, paint);
        Paint shade = new Paint();
        shade.setColor(0x66000000);
        shade.setXfermode(new android.graphics.PorterDuffXfermode(android.graphics.PorterDuff.Mode.SRC_ATOP));
        on.drawRect(all, shade);
        if (!whole) {
            shade.setXfermode(new android.graphics.PorterDuffXfermode(android.graphics.PorterDuff.Mode.DST_IN));
            shade.setColor(0xFF000000);
            shade.setShader(new LinearGradient(0, h - band * 1.4f, 0, h - band * 0.8f, 0, 0xFF000000, Shader.TileMode.CLAMP));
            on.drawRect(all, shade);
        }
        on.restore();
        return out;
    }

    /** A picture over all of a size, its middle where it doesn't fit. */
    private static Shader filled(Bitmap b, float w, float h) {
        float scale = Math.max(w / b.getWidth(), h / b.getHeight());
        Matrix m = new Matrix();
        m.setScale(scale, scale);
        m.postTranslate((w - b.getWidth() * scale) / 2, (h - b.getHeight() * scale) / 2);
        BitmapShader s = new BitmapShader(b, Shader.TileMode.CLAMP, Shader.TileMode.CLAMP);
        s.setLocalMatrix(m);
        return s;
    }
}
