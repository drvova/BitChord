package com.music.bitchord.blood;

import android.app.Activity;
import android.graphics.Color;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.Gravity;
import android.widget.TextView;

/** Says so on a device whose graphics Blood can't draw with, where the app's own window would stay black. */
public final class Unfit extends Activity {
    static final String WORDS = "This version of BitChord can't run here.\n\nIt draws with Vulkan 1.1, which this device doesn't have. BitChord's other Android app does without it.";

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        TextView text = new TextView(this);
        text.setText(WORDS);
        text.setTextColor(Color.WHITE);
        text.setBackgroundColor(Color.BLACK);
        text.setTextSize(TypedValue.COMPLEX_UNIT_SP, 20);
        text.setGravity(Gravity.CENTER);
        int room = (int) (48 * getResources().getDisplayMetrics().density);
        text.setPadding(room, room, room, room);
        setContentView(text);
    }
}
