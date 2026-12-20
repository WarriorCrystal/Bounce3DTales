package com.port.bouncetales;
import android.app.Activity;
import android.content.pm.ActivityInfo;
import android.graphics.Color;
import android.os.Build;
import android.os.Bundle;
import android.view.KeyEvent;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.view.WindowManager;
import android.widget.FrameLayout;
import java.util.Locale;
import javax.microedition.midlet.MIDlet;

public class MainActivity extends Activity implements GameView.Ready {
    private GameView view;
    private boolean started, hidden;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON
                | WindowManager.LayoutParams.FLAG_FULLSCREEN);
        setVolumeControlStream(android.media.AudioManager.STREAM_MUSIC);
        Host.context = getApplicationContext();
        Host.activity = this;
        System.setProperty("microedition.platform", "Nokia");
        System.setProperty("microedition.locale", language());

        view = new GameView(this, this);
        Host.view = view;
        FrameLayout root = new FrameLayout(this);
        root.setBackgroundColor(Color.BLACK);
        root.addView(view);
        if (Build.VERSION.SDK_INT >= 30) {
            // Stay clear of camera cut-outs and gesture areas.
            root.setOnApplyWindowInsetsListener(new View.OnApplyWindowInsetsListener() {
                public WindowInsets onApplyWindowInsets(View v, WindowInsets in) {
                    android.graphics.Insets i = in.getInsetsIgnoringVisibility(
                            WindowInsets.Type.displayCutout() | WindowInsets.Type.navigationBars());
                    v.setPadding(i.left, i.top, i.right, i.bottom);
                    return WindowInsets.CONSUMED;
                }
            });
        }
        setContentView(root);
        view.requestFocus();
    }

    /** Picks the bundled language file closest to the phone's language. */
    private String language() {
        Locale l = Locale.getDefault();
        String lang = l.getLanguage();
        if (lang.equals("iw")) lang = "he";
        if (lang.equals("in")) lang = "id";
        if (lang.equals("nb")) lang = "no";
        String[] names = {lang + "-" + l.getCountry(), lang,
                lang.equals("es") ? (l.getCountry().equals("ES") ? "es-ES" : "es-US") : null,
                lang.equals("en") ? "en-US" : null, lang.equals("pt") ? "pt-PT" : null,
                lang.equals("zh") ? "zh-CN" : null};
        for (String n : names) {
            if (n != null && exists(n)) return n;
        }
        String[] others = {"BD", "BG", "CZ", "DK", "EE", "FI", "GE", "GR", "HR", "HU", "ID", "IL", "IN", "IS",
                "KG", "KH", "KZ", "LT", "LV", "MK", "MN", "MY", "NG", "NL", "NO", "PH", "PL", "RO", "RU",
                "SK", "SI", "TH", "TJ", "TR", "UA", "UZ", "VN", "YU", "ZA", "AZ", "BA", "ET"};
        for (String c : others) {
            if (exists(lang + "-" + c)) return lang + "-" + c;
        }
        return "en-US";
    }

    private boolean exists(String name) {
        return getClass().getResource("/lang." + name) != null;
    }

    public void onSized() {
        view.post(new Runnable() {
            public void run() {
                if (started) return;
                started = true;
                // The game reads the screen size once, so keep this orientation from here on.
                setRequestedOrientation(view.getWidth() > view.getHeight()
                        ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE
                        : ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT);
                try {
                    // The game's classes are unmodified and live in the default package.
                    ((MIDlet) Class.forName("RMIDlet").newInstance()).hostStart();
                } catch (Exception e) {
                    throw new RuntimeException(e);
                }
            }
        });
    }

    @Override
    public void onWindowFocusChanged(boolean focus) {
        super.onWindowFocusChanged(focus);
        if (focus && Build.VERSION.SDK_INT >= 30) {
            WindowInsetsController c = getWindow().getInsetsController();
            c.setSystemBarsBehavior(WindowInsetsController.BEHAVIOR_SHOW_TRANSIENT_BARS_BY_SWIPE);
            c.hide(WindowInsets.Type.systemBars());
        } else if (focus) {
            getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
                    | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN);
        }
    }

    @Override
    protected void onPause() {
        super.onPause();
        view.releaseAll();
        if (Host.current != null) {
            hidden = true;
            Host.current.hostVisible(false);
        }
    }

    @Override
    protected void onResume() {
        super.onResume();
        if (hidden && Host.current != null) {
            hidden = false;
            Host.current.hostVisible(true);
        }
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        // The game keeps everything in static fields, so a closed game needs a fresh process.
        if (isFinishing()) android.os.Process.killProcess(android.os.Process.myPid());
    }

    /** Gamepads and keyboards. */
    private static int gameKey(int code) {
        if (code >= KeyEvent.KEYCODE_0 && code <= KeyEvent.KEYCODE_9) return '0' + code - KeyEvent.KEYCODE_0;
        switch (code) {
            case KeyEvent.KEYCODE_DPAD_UP: return GameView.UP;
            case KeyEvent.KEYCODE_DPAD_DOWN: return GameView.DOWN;
            case KeyEvent.KEYCODE_DPAD_LEFT: return GameView.LEFT;
            case KeyEvent.KEYCODE_DPAD_RIGHT: return GameView.RIGHT;
            case KeyEvent.KEYCODE_DPAD_CENTER:
            case KeyEvent.KEYCODE_ENTER:
            case KeyEvent.KEYCODE_SPACE:
            case KeyEvent.KEYCODE_BUTTON_A: return GameView.FIRE;
            case KeyEvent.KEYCODE_BUTTON_X:
            case KeyEvent.KEYCODE_BUTTON_Y:
            case KeyEvent.KEYCODE_STAR: return GameView.STAR;
            case KeyEvent.KEYCODE_BUTTON_SELECT: return GameView.SOFT_LEFT;
            case KeyEvent.KEYCODE_BUTTON_START:
            case KeyEvent.KEYCODE_BUTTON_B:
            case KeyEvent.KEYCODE_ESCAPE:
            case KeyEvent.KEYCODE_BACK: return GameView.SOFT_RIGHT;
            default: return 0;
        }
    }

    @Override
    public boolean dispatchKeyEvent(KeyEvent e) {
        int key = gameKey(e.getKeyCode());
        if (key == 0) return super.dispatchKeyEvent(e);
        if (e.getRepeatCount() == 0) GameView.send(key, e.getAction() == KeyEvent.ACTION_DOWN);
        return true;
    }
}
