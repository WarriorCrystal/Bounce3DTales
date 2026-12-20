package javax.microedition.lcdui.game;
import javax.microedition.lcdui.Canvas;
import javax.microedition.lcdui.Graphics;
import com.port.bouncetales.Host;
public abstract class GameCanvas extends Canvas {
    protected GameCanvas(boolean suppressKeyEvents) { }
    protected Graphics getGraphics() { return Host.backGraphics(); }
    public void flushGraphics() { Host.present(); }
    public void paint(Graphics g) { }
}
