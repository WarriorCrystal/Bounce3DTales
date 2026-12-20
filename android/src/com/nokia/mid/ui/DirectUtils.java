package com.nokia.mid.ui;
import javax.microedition.lcdui.Graphics;
public class DirectUtils {
    public static DirectGraphics getDirectGraphics(final Graphics g) {
        return new DirectGraphics() {
            public void fillPolygon(int[] xs, int xOff, int[] ys, int yOff, int n, int argb) {
                g.fillPolygonARGB(xs, xOff, ys, yOff, n, argb);
            }
        };
    }
}
