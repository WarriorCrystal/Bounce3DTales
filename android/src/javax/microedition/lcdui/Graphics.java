package javax.microedition.lcdui;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.RectF;

/** MIDP drawing calls in the game's own (low resolution) coordinates, on a scaled Android canvas. */
public class Graphics {
    private final Canvas canvas;
    private final int base;
    private final Paint fill = new Paint();
    private final Paint stroke = new Paint();
    private final Paint arc = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint image = new Paint(Paint.FILTER_BITMAP_FLAG);
    private final Path path = new Path();
    private final RectF rect = new RectF();
    private int clipX, clipY, clipW, clipH;
    private int color = 0xff000000;
    private Font font;

    Graphics(Canvas canvas, float scale, int w, int h) {
        this.canvas = canvas;
        canvas.scale(scale, scale);
        base = canvas.save();
        clipW = w;
        clipH = h;
        // Edge smoothing would leave hairline seams between the triangles that make up the terrain.
        fill.setAntiAlias(false);
        stroke.setAntiAlias(false);
        stroke.setStyle(Paint.Style.STROKE);
        stroke.setStrokeWidth(1f);
        setColor(0);
    }

    public static Graphics host(Canvas canvas, float scale, int w, int h) {
        return new Graphics(canvas, scale, w, h);
    }

    public void setColor(int rgb) {
        color = 0xff000000 | rgb;
        fill.setColor(color);
        stroke.setColor(color);
        arc.setColor(color);
    }
    public void setFont(Font f) { font = f; }
    public int getClipX() { return clipX; }
    public int getClipY() { return clipY; }
    public int getClipWidth() { return clipW; }
    public int getClipHeight() { return clipH; }

    /** MIDP replaces the clip; Android can only narrow it, so restore first. */
    public void setClip(int x, int y, int w, int h) {
        clipX = x;
        clipY = y;
        clipW = Math.max(w, 0);
        clipH = Math.max(h, 0);
        canvas.restoreToCount(base);
        canvas.save();
        canvas.clipRect(x, y, x + clipW, y + clipH);
    }

    public void fillRect(int x, int y, int w, int h) {
        if (w > 0 && h > 0) canvas.drawRect(x, y, x + w, y + h, fill);
    }
    public void drawRect(int x, int y, int w, int h) {
        if (w >= 0 && h >= 0) canvas.drawRect(x + .5f, y + .5f, x + w + .5f, y + h + .5f, stroke);
    }
    public void fillArc(int x, int y, int w, int h, int start, int sweep) {
        if (w <= 0 || h <= 0) return;
        rect.set(x, y, x + w, y + h);
        if (sweep >= 360 || sweep <= -360) canvas.drawOval(rect, arc);
        else canvas.drawArc(rect, -start, -sweep, true, arc);
    }
    public void fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3) {
        path.rewind();
        path.moveTo(x1, y1);
        path.lineTo(x2, y2);
        path.lineTo(x3, y3);
        path.close();
        canvas.drawPath(path, fill);
    }
    /** Used by the Nokia DirectGraphics API: colour includes alpha and does not change the pen colour. */
    public void fillPolygonARGB(int[] xs, int xOff, int[] ys, int yOff, int n, int argb) {
        if (n < 3) return;
        path.rewind();
        path.moveTo(xs[xOff], ys[yOff]);
        for (int i = 1; i < n; i++) path.lineTo(xs[xOff + i], ys[yOff + i]);
        path.close();
        fill.setColor(argb);
        canvas.drawPath(path, fill);
        fill.setColor(color);
    }

    public void drawRegion(Image src, int sx, int sy, int w, int h, int transform, int x, int y, int anchor) {
        int iw = src.getWidth(), ih = src.getHeight();
        if (sx < 0) { w += sx; sx = 0; }
        if (sy < 0) { h += sy; sy = 0; }
        w = Math.min(w, iw - sx);
        h = Math.min(h, ih - sy);
        if (w <= 0 || h <= 0) return;
        boolean turned = transform >= 4;
        int dw = turned ? h : w, dh = turned ? w : h;
        if ((anchor & 1) != 0) x -= dw / 2;
        else if ((anchor & 8) != 0) x -= dw;
        if ((anchor & 2) != 0) y -= dh / 2;
        else if ((anchor & 32) != 0) y -= dh;
        Bitmap b = src.region(sx, sy, w, h);
        if (transform == 0) {
            rect.set(x, y, x + w, y + h);
            canvas.drawBitmap(b, null, rect, image);
            return;
        }
        Matrix m = new Matrix();
        switch (transform) {
            case 1: m.setScale(1, -1); break;
            case 2: m.setScale(-1, 1); break;
            case 3: m.setRotate(180); break;
            case 4: m.setScale(-1, 1); m.postRotate(270); break;
            case 5: m.setRotate(90); break;
            case 6: m.setRotate(270); break;
            case 7: m.setScale(-1, 1); m.postRotate(90); break;
        }
        RectF bounds = new RectF(0, 0, w, h);
        m.mapRect(bounds);
        m.postTranslate(x - bounds.left, y - bounds.top);
        canvas.drawBitmap(b, m, image);
    }

    public void drawRGB(int[] rgb, int off, int scan, int x, int y, int w, int h, boolean alpha) {
        if (w <= 0 || h <= 0) return;
        Bitmap b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        b.setHasAlpha(alpha);
        b.setPixels(rgb, off, scan, 0, 0, w, h);
        canvas.drawBitmap(b, x, y, image);
    }

    public void drawSubstring(String s, int off, int len, int x, int y, int anchor) {
        if (font == null || len <= 0) return;
        float width = font.paint.measureText(s, off, off + len);
        float left = x;
        if ((anchor & 1) != 0) left -= width / 2;
        else if ((anchor & 8) != 0) left -= width;
        float base = y;
        if ((anchor & 64) == 0) {
            base += font.baseline();
            if ((anchor & 32) != 0) base -= font.getHeight();
        }
        font.paint.setColor(color);
        canvas.drawText(s, off, off + len, left, base, font.paint);
    }
}
