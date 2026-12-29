package com.music.bitchord.blood;

import android.app.Activity;
import android.os.Bundle;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.webkit.CookieManager;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.LinearLayout;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Google's own sign-in page: `YtMusicLoginScreen.kt`. The password goes to Google and is never seen
 * here. What is taken is YouTube Music's cookie, and only when the button is pressed, since an account
 * with several channels still has one to choose. It is left in a file for the app, app/account.blood.
 */
public final class LoginActivity extends Activity {
    static final String START = "https://accounts.google.com/ServiceLogin?ltmpl=music&service=youtube"
        + "&prompt=select_account&continue=https%3A%2F%2Fmusic.youtube.com%2F";
    static final String MUSIC = "https://music.youtube.com";
    private static final String PROBE = "(function(){try{var g=function(k){var v=window.ytcfg.get(k);return v==null?'':String(v)};"
        + "return {on:!!window.ytcfg.get('LOGGED_IN'),page:g('DELEGATED_SESSION_ID'),user:g('DATASYNC_ID'),index:g('SESSION_INDEX'),visitor:g('VISITOR_DATA')}}"
        + "catch(e){return null}})()";

    private WebView web;
    private Button use;
    private boolean left;

    @Override protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        web = new WebView(this);
        web.getSettings().setJavaScriptEnabled(true);
        web.getSettings().setDomStorageEnabled(true);
        web.setWebViewClient(new WebViewClient() {
            @Override public void onPageFinished(WebView v, String url) { use.setVisibility(music(url) ? View.VISIBLE : View.GONE); }
        });
        use = new Button(this);
        use.setText("Use this account");
        use.setVisibility(View.GONE);
        use.setOnClickListener(v -> take());
        LinearLayout page = new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setFitsSystemWindows(true);
        page.setGravity(Gravity.CENTER_HORIZONTAL);
        page.addView(web, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 0, 1));
        page.addView(use, new LinearLayout.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.WRAP_CONTENT));
        setContentView(page);
        // Nobody is signed in here from last time.
        CookieManager.getInstance().removeAllCookies(done -> web.loadUrl(START));
    }

    static boolean music(String url) { return url != null && url.startsWith(MUSIC + "/"); }

    private void take() {
        if (!music(web.getUrl())) return;
        web.evaluateJavascript(PROBE, raw -> {
            String text = session(raw, CookieManager.getInstance().getCookie(MUSIC));
            if (text != null) { leave(text); finish(); }
        });
    }

    /** What `account.read` reads, or null while nobody is signed in on the page. */
    static String session(String raw, String cookie) {
        try {
            JSONObject o = new JSONObject(raw);
            if (cookie == null || !o.getBoolean("on")) return null;
            String page = o.getString("page"), user = page.isEmpty() ? o.getString("user") : page;
            return cookie + "\n" + page + "\n" + user + "\n" + o.getString("index") + "\n" + o.getString("visitor");
        } catch (JSONException e) {
            return null;
        }
    }

    private void leave(String text) {
        left = true;
        File part = new File(getFilesDir(), "sign-in.part"), whole = new File(getFilesDir(), "sign-in");
        try (FileOutputStream out = new FileOutputStream(part)) {
            out.write(text.getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            return;
        }
        // Whole or not at all: the app may be looking.
        part.renameTo(whole);
    }

    @Override public void onBackPressed() { if (web.canGoBack()) web.goBack(); else super.onBackPressed(); }

    @Override protected void onDestroy() {
        // An empty file says that nothing came of it.
        if (!left) leave("");
        CookieManager.getInstance().removeAllCookies(null);
        web.destroy();
        super.onDestroy();
    }
}
