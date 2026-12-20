package com.port.bouncetales;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.Rect;
import android.graphics.RectF;
import android.util.SparseArray;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import java.util.ArrayList;

/** Shows the game picture and the touch controls. */
public class GameView extends SurfaceView implements SurfaceHolder.Callback {
    static final int UP = -1, DOWN = -2, LEFT = -3, RIGHT = -4, FIRE = -5, SOFT_LEFT = -6, SOFT_RIGHT = -7, STAR = '*';

    private static final class Button {
        final int key;
        final float x, y, r;
        Button(int key, float x, float y, float r) { this.key = key; this.x = x; this.y = y; this.r = r; }
    }

    interface Ready { void onSized(); }

    private final Ready ready;
    private final ArrayList<Button> buttons = new ArrayList<Button>();
    private final Rect picture = new Rect();
    private final Paint blit = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final SparseArray<Integer> touches = new SparseArray<Integer>();
    private boolean surface, sized;
    private Bitmap last;

    GameView(Context context, Ready ready) {
        super(context);
        this.ready = ready;
        getHolder().addCallback(this);
        setFocusable(true);
        setFocusableInTouchMode(true);
    }

    public void surfaceCreated(SurfaceHolder h) { }

    public void surfaceChanged(SurfaceHolder h, int format, int w, int ht) {
        synchronized (this) {
            surface = true;
            if (sized) layout(w, ht);
        }
        if (sized) {
            present(last);
        } else {
            removeCallbacks(settle);
            postDelayed(settle, 500);
        }
    }

    private final Runnable settle = new Runnable() {
        public void run() {
            synchronized (GameView.this) {
                if (sized || !surface) return;
                layout(getWidth(), getHeight());
                sized = true;
            }
            ready.onSized();
        }
    };

    public synchronized void surfaceDestroyed(SurfaceHolder h) { surface = false; }

    /** Portrait: picture on top, controls below. Landscape: wide picture with controls over it. */
    private void layout(int w, int h) {
        float dp = getResources().getDisplayMetrics().density;
        boolean landscape = w > h;
        float unit = Math.min(w, h);
        float big = Math.min(46 * dp, unit * .13f), small = big * .68f;
        if (!sized) {
            int gw, gh;
            float fit;
            if (landscape) {
                gh = 320;
                fit = h / (float) gh;
                gw = Math.round(w / fit);
            } else {
                gw = 240;
                fit = w / (float) gw;
                gh = Math.max(320, Math.min(400, Math.round((h - big * 5f) / fit)));
                fit = Math.min(fit, h / (float) gh);
            }
            Host.setScreen(gw, gh, Math.min(3f, Math.max(1f, fit)));
        }
        float fit = Math.min(w / (float) Host.width, h / (float) Host.height);
        int pw = Math.round(Host.width * fit), ph = Math.round(Host.height * fit);
        int left = (w - pw) / 2, top = landscape ? (h - ph) / 2 : 0;
        picture.set(left, top, left + pw, top + ph);

        buttons.clear();
        float pad = big * .35f;
        // Keep the bottom strip of the picture free: the game prints its soft key labels there.
        float floor = landscape ? picture.bottom - 26 * fit : h - pad;
        float rowY = floor - big - (landscape ? 0 : pad);
        buttons.add(new Button(LEFT, pad + big, rowY, big));
        buttons.add(new Button(RIGHT, pad * 2 + big * 3, rowY, big));
        buttons.add(new Button(FIRE, w - pad - big * 1.15f, rowY, big * 1.15f));
        buttons.add(new Button(UP, w - pad * 2 - big * 2.3f - small, rowY - small, small));
        buttons.add(new Button(DOWN, w - pad * 2 - big * 2.3f - small, rowY + small + pad / 2, small));
        float upper = rowY - big - small - pad;
        buttons.add(new Button(STAR, w - pad - small, upper, small));
        buttons.add(new Button(SOFT_RIGHT, w - pad * 2 - small * 3, upper, small));
    }

    synchronized void present(Bitmap frame) {
        if (!surface || frame == null) return;
        last = frame;
        Canvas c = getHolder().lockHardwareCanvas();
        if (c == null) return;
        try {
            c.drawColor(Color.BLACK);
            c.drawBitmap(frame, null, picture, blit);
            for (Button b : buttons) draw(c, b);
        } finally {
            getHolder().unlockCanvasAndPost(c);
        }
    }

    private void draw(Canvas c, Button b) {
        boolean down = false;
        for (int i = 0; i < touches.size(); i++) down |= touches.valueAt(i) == b.key;
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(down ? 0xa0ffffff : 0x48000000);
        c.drawCircle(b.x, b.y, b.r, paint);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(b.r * .06f);
        paint.setColor(0xa0ffffff);
        c.drawCircle(b.x, b.y, b.r, paint);
        paint.setStyle(Paint.Style.FILL);
        paint.setColor(down ? 0xff202020 : 0xe0ffffff);
        float s = b.r * .42f;
        if (b.key == LEFT) triangle(c, b.x - s, b.y, b.x + s * .7f, b.y - s, b.x + s * .7f, b.y + s);
        else if (b.key == RIGHT) triangle(c, b.x + s, b.y, b.x - s * .7f, b.y - s, b.x - s * .7f, b.y + s);
        else if (b.key == UP) triangle(c, b.x, b.y - s, b.x - s, b.y + s * .7f, b.x + s, b.y + s * .7f);
        else if (b.key == DOWN) triangle(c, b.x, b.y + s, b.x - s, b.y - s * .7f, b.x + s, b.y - s * .7f);
        else if (b.key == SOFT_RIGHT) {
            c.drawRect(b.x - s * .7f, b.y - s, b.x - s * .2f, b.y + s, paint);
            c.drawRect(b.x + s * .2f, b.y - s, b.x + s * .7f, b.y + s, paint);
        } else if (b.key == STAR) {
            Path p = new Path();
            for (int i = 0; i < 10; i++) {
                double a = Math.PI * i / 5 - Math.PI / 2;
                float r = (i & 1) == 0 ? s * 1.35f : s * .58f;
                float x = b.x + (float) Math.cos(a) * r, y = b.y + (float) Math.sin(a) * r;
                if (i == 0) p.moveTo(x, y); else p.lineTo(x, y);
            }
            p.close();
            c.drawPath(p, paint);
        } else {
            c.drawCircle(b.x, b.y, s * .8f, paint);
        }
    }

    private void triangle(Canvas c, float x1, float y1, float x2, float y2, float x3, float y3) {
        Path p = new Path();
        p.moveTo(x1, y1);
        p.lineTo(x2, y2);
        p.lineTo(x3, y3);
        p.close();
        c.drawPath(p, paint);
    }

    /** Which game key is under a finger; 0 for none. */
    private int keyAt(float x, float y, boolean first) {
        Button best = null;
        float bestDistance = 1.35f;
        for (Button b : buttons) {
            float d = (float) Math.hypot(x - b.x, y - b.y) / b.r;
            if (d < bestDistance) {
                best = b;
                bestDistance = d;
            }
        }
        if (best != null) return best.key;
        // Tapping a soft key label inside the picture presses that soft key.
        if (first && picture.contains((int) x, (int) y)
                && y > picture.bottom - 30f * picture.height() / Host.height) {
            float third = (x - picture.left) * 3 / picture.width();
            return third < 1 ? SOFT_LEFT : third < 2 ? FIRE : SOFT_RIGHT;
        }
        return 0;
    }

    private void set(int pointer, int key) {
        Integer old = touches.get(pointer);
        int previous = old == null ? 0 : old;
        if (previous == key) return;
        touches.remove(pointer);
        if (previous != 0 && touches.indexOfValue(previous) < 0) send(previous, false);
        if (key != 0) {
            boolean held = touches.indexOfValue(key) >= 0;
            touches.put(pointer, key);
            if (!held) send(key, true);
        }
    }

    static void send(int key, boolean down) {
        javax.microedition.lcdui.Canvas c = Host.current;
        if (c != null) c.hostKey(key, down);
    }

    void releaseAll() {
        for (int i = touches.size() - 1; i >= 0; i--) set(touches.keyAt(i), 0);
    }

    @Override
    public boolean onTouchEvent(MotionEvent e) {
        int action = e.getActionMasked(), index = e.getActionIndex();
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                set(e.getPointerId(index), keyAt(e.getX(index), e.getY(index), true));
                break;
            case MotionEvent.ACTION_MOVE:
                for (int i = 0; i < e.getPointerCount(); i++) {
                    Integer held = touches.get(e.getPointerId(i));
                    // Soft keys taps do not slide.
                    if (held != null && held == SOFT_LEFT) continue;
                    set(e.getPointerId(i), keyAt(e.getX(i), e.getY(i), false));
                }
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                set(e.getPointerId(index), 0);
                break;
            case MotionEvent.ACTION_CANCEL:
                releaseAll();
                break;
        }
        return true;
    }
}
