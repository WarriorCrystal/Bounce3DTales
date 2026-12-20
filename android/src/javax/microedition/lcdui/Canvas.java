package javax.microedition.lcdui;
import com.port.bouncetales.Host;
public abstract class Canvas extends Displayable {
    public int getWidth() { return Host.width; }
    public int getHeight() { return Host.height; }
    public void setFullScreenMode(boolean full) { }
    public int getGameAction(int key) {
        switch (key) {
            case -1: return 1;
            case -2: return 6;
            case -3: return 2;
            case -4: return 5;
            case -5: return 8;
            default: return 0;
        }
    }
    protected void keyPressed(int key) { }
    protected void keyReleased(int key) { }
    protected void showNotify() { }
    protected void hideNotify() { }
    protected void paint(Graphics g) { }
    public final void hostKey(int key, boolean down) { if (down) keyPressed(key); else keyReleased(key); }
    public final void hostVisible(boolean visible) { if (visible) showNotify(); else hideNotify(); }
}
