package com.music.bitchord.blood;

import android.app.Activity;
import android.content.ComponentName;
import android.content.Context;
import android.content.pm.PackageManager;
import android.view.View;
import android.view.WindowManager;

/** The icon on the home screen, `AppIcon.kt`, and what the window does while the player is open. */
final class Dress {
    /** The names of the aliases in the manifest, without "Launcher"; `ICONS_HOME` in app/dress.blood has the same. */
    static final String[] ICONS = {
        "Default", "Monochrome", "GlassLight", "GlassDark", "GlassClear", "GlassClearDark", "NeonSilver", "NeonCyan", "NeonViolet",
        "SamsungGlass", "SamsungGlassDark", "SamsungGlassClear", "SamsungGlassClearDark", "SamsungNeonSilver", "SamsungNeonCyan", "SamsungNeonViolet",
        "PixelGlass", "PixelGlassDark", "PixelGlassClear", "PixelGlassClearDark", "PixelNeonSilver", "PixelNeonCyan", "PixelNeonViolet",
    };

    private static ComponentName alias(Context c, String icon) { return new ComponentName(c.getPackageName(), "com.music.bitchord.blood.Launcher" + icon); }

    /** The one that is on. */
    static String icon(Context c) {
        for (String icon : ICONS)
            if (c.getPackageManager().getComponentEnabledSetting(alias(c, icon)) == PackageManager.COMPONENT_ENABLED_STATE_ENABLED) return icon;
        return "Default";
    }

    /** Turns it on before the others go off, so that there is one at any time. */
    static void icon(Context c, String to) {
        boolean known = false;
        for (String icon : ICONS) known |= icon.equals(to);
        if (!known) return;
        PackageManager packages = c.getPackageManager();
        packages.setComponentEnabledSetting(alias(c, to), PackageManager.COMPONENT_ENABLED_STATE_ENABLED, PackageManager.DONT_KILL_APP);
        for (String icon : ICONS)
            if (!icon.equals(to)) packages.setComponentEnabledSetting(alias(c, icon), PackageManager.COMPONENT_ENABLED_STATE_DISABLED, PackageManager.DONT_KILL_APP);
    }

    /** `State.window_bits`: 1 keeps the screen on, 2 hides the clock and the battery. Called on the main thread. */
    @SuppressWarnings("deprecation") // What replaced it needs Android 11.
    static void window(Activity a, String bits) {
        if (a == null) return;
        int on;
        try { on = Integer.parseInt(bits); } catch (NumberFormatException e) { return; }
        if ((on & 1) != 0) a.getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON); else a.getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        View root = a.getWindow().getDecorView();
        int both = View.SYSTEM_UI_FLAG_FULLSCREEN | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY, now = root.getSystemUiVisibility();
        root.setSystemUiVisibility((on & 2) != 0 ? now | both : now & ~both);
    }

    private Dress() {}
}
