package javax.microedition.lcdui;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import java.io.IOException;
import java.io.InputStream;
import java.util.HashMap;
public class Image {
    final Bitmap bitmap;
    private final boolean mutable;
    /** Sprite regions cut out of this image, so filtering never bleeds in neighbouring sprites. */
    private HashMap<Long, Bitmap> regions;

    Image(Bitmap bitmap, boolean mutable) { this.bitmap = bitmap; this.mutable = mutable; }

    public static Image createImage(int w, int h) {
        Bitmap b = Bitmap.createBitmap(w, h, Bitmap.Config.ARGB_8888);
        b.eraseColor(0xffffffff);
        return new Image(b, true);
    }
    public static Image createImage(byte[] data, int off, int len) {
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inScaled = false;
        Bitmap b = BitmapFactory.decodeByteArray(data, off, len, o);
        if (b == null) throw new IllegalArgumentException("bad image data");
        return new Image(b, false);
    }
    public static Image createImage(String name) throws IOException {
        InputStream in = Image.class.getResourceAsStream(name);
        if (in == null) throw new IOException("missing " + name);
        BitmapFactory.Options o = new BitmapFactory.Options();
        o.inScaled = false;
        Bitmap b = BitmapFactory.decodeStream(in, null, o);
        in.close();
        if (b == null) throw new IOException("bad image " + name);
        return new Image(b, false);
    }
    public static Image createImage(Image src) {
        return new Image(src.bitmap.copy(Bitmap.Config.ARGB_8888, false), false);
    }
    public static Image createRGBImage(int[] rgb, int w, int h, boolean alpha) {
        int[] px = rgb;
        if (!alpha) {
            px = new int[w * h];
            for (int i = 0; i < px.length; i++) px[i] = rgb[i] | 0xff000000;
        }
        return new Image(Bitmap.createBitmap(px, w, h, Bitmap.Config.ARGB_8888), false);
    }
    public Graphics getGraphics() {
        if (!mutable) throw new IllegalStateException();
        return new Graphics(new Canvas(bitmap), 1f, bitmap.getWidth(), bitmap.getHeight());
    }
    public int getWidth() { return bitmap.getWidth(); }
    public int getHeight() { return bitmap.getHeight(); }
    public void getRGB(int[] out, int off, int scan, int x, int y, int w, int h) {
        bitmap.getPixels(out, off, scan, x, y, w, h);
    }
    synchronized Bitmap region(int x, int y, int w, int h) {
        if (mutable) return Bitmap.createBitmap(bitmap, x, y, w, h);
        if (x == 0 && y == 0 && w == bitmap.getWidth() && h == bitmap.getHeight()) return bitmap;
        if (regions == null) regions = new HashMap<Long, Bitmap>();
        Long key = ((long) x << 48) | ((long) y << 32) | ((long) w << 16) | h;
        Bitmap b = regions.get(key);
        if (b == null) {
            b = Bitmap.createBitmap(bitmap, x, y, w, h);
            regions.put(key, b);
        }
        return b;
    }
}
