package com.port.bouncetales;
import android.app.Activity;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.os.SystemClock;
import javax.microedition.lcdui.Graphics;

/** Shared state between the MIDP replacement classes and the activity. */
public class Host {
    private static final long FRAME_MS = 25;

    public static Context context;
    static Activity activity;
    static GameView view;
    public static volatile javax.microedition.lcdui.Canvas current;

    /** Size of the screen the game believes it runs on. */
    public static int width = 240, height = 320;
    static float scale = 3f;
    static Bitmap back;
    private static long lastFrame;

    static synchronized void setScreen(int w, int h, float s) {
        width = w;
        height = h;
        scale = s;
        back = Bitmap.createBitmap(Math.round(w * s), Math.round(h * s), Bitmap.Config.ARGB_8888);
    }

    public static Graphics backGraphics() {
        return Graphics.host(new Canvas(back), scale, width, height);
    }

    /** Called from the game's threads once a frame is drawn; also paces the game loop. */
    public static void present() {
        long wait = lastFrame + FRAME_MS - SystemClock.uptimeMillis();
        if (wait > 0) SystemClock.sleep(wait);
        lastFrame = SystemClock.uptimeMillis();
        GameView v = view;
        if (v != null) v.present(back);
    }

    public static void quit() {
        final Activity a = activity;
        if (a == null) return;
        a.runOnUiThread(new Runnable() {
            public void run() {
                a.finishAndRemoveTask();
            }
        });
    }
}
