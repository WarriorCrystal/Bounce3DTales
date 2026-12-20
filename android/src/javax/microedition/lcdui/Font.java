package javax.microedition.lcdui;
import android.graphics.Paint;
import android.graphics.Typeface;
public final class Font {
    final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG | Paint.LINEAR_TEXT_FLAG);
    private final int height;
    private Font(int style, int size) {
        int s = ((style & 1) != 0 ? Typeface.BOLD : 0) | ((style & 2) != 0 ? Typeface.ITALIC : 0);
        paint.setTypeface(Typeface.create("sans-serif-condensed", s));
        float px = size == 8 ? 14f : size == 16 ? 19f : 16.5f;
        paint.setTextSize(px);
        height = (int) Math.ceil(px * 1.2f);
    }
    public static Font getFont(int face, int style, int size) { return new Font(style, size); }
    public int getHeight() { return height; }
    public int substringWidth(String s, int off, int len) {
        return (int) Math.ceil(paint.measureText(s, off, off + len));
    }
    /** Distance from the top of the text box to the baseline. */
    float baseline() {
        Paint.FontMetrics m = paint.getFontMetrics();
        return (height - (m.descent - m.ascent)) / 2f - m.ascent;
    }
}
