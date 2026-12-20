package javax.microedition.lcdui;
import javax.microedition.midlet.MIDlet;
import com.port.bouncetales.Host;
public class Display {
    private static final Display INSTANCE = new Display();
    public static Display getDisplay(MIDlet m) { return INSTANCE; }
    public void setCurrent(Displayable d) { Host.current = (Canvas) d; }
}
