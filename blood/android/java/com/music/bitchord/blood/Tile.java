package com.music.bitchord.blood;

import android.app.PendingIntent;
import android.content.Intent;
import android.os.Build;
import android.service.quicksettings.TileService;

/** The tile among the quick settings: plays and pauses, and opens the app when nothing is open in it. */
public final class Tile extends TileService {
    /** The one in sight, if it is. */
    static Tile on;

    @Override public void onStartListening() { on = this; draw(); }
    @Override public void onStopListening() { on = null; }

    @Override public void onClick() {
        if (MainActivity.press("toggle")) { draw(); return; }
        Intent open = new Intent(this, MainActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        if (Build.VERSION.SDK_INT >= 34) startActivityAndCollapse(PendingIntent.getActivity(this, 0, open, PendingIntent.FLAG_IMMUTABLE));
        else older(open);
    }

    @SuppressWarnings({ "deprecation", "StartActivityAndCollapseDeprecated" })
    private void older(Intent open) { startActivityAndCollapse(open); }

    void draw() {
        android.service.quicksettings.Tile tile = getQsTile();
        if (tile == null) return;
        MainActivity.Card card = MainActivity.on == null ? null : MainActivity.Card.read();
        tile.setState(card != null && card.playing() ? android.service.quicksettings.Tile.STATE_ACTIVE : android.service.quicksettings.Tile.STATE_INACTIVE);
        if (Build.VERSION.SDK_INT >= 29) tile.setSubtitle(card == null ? null : card.title);
        tile.updateTile();
    }
}
