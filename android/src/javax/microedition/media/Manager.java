package javax.microedition.media;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import com.port.bouncetales.Host;
import com.port.bouncetales.MidiPlayer;
public class Manager {
    private static int counter;
    public static synchronized Player createPlayer(InputStream in, String type) throws IOException {
        File f = new File(Host.context.getCacheDir(), "music" + (counter++ & 3) + ".mid");
        FileOutputStream out = new FileOutputStream(f);
        byte[] buf = new byte[4096];
        for (int n; (n = in.read(buf)) > 0; ) out.write(buf, 0, n);
        out.close();
        return new MidiPlayer(f);
    }
}
