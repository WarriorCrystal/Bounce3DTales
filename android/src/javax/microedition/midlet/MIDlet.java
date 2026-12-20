package javax.microedition.midlet;
import com.port.bouncetales.Host;
public abstract class MIDlet {
    protected abstract void startApp();
    protected abstract void pauseApp();
    protected abstract void destroyApp(boolean unconditional);
    public final void hostStart() { startApp(); }
    public final void notifyDestroyed() { Host.quit(); }
    public final void notifyPaused() { }
    /** The bundled manifest carries a repacker's "more games" link; it is deliberately not exposed. */
    public final String getAppProperty(String key) { return null; }
    public final boolean platformRequest(String url) { return false; }
}
