package javax.microedition.rms;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.util.ArrayList;
import com.port.bouncetales.Host;

/** Save data: one file per record store in the app's private storage. */
public class RecordStore {
    private final File file;
    private final ArrayList<byte[]> records = new ArrayList<byte[]>();

    private RecordStore(File file) { this.file = file; }

    public static RecordStore openRecordStore(String name, boolean create) throws RecordStoreException {
        RecordStore s = new RecordStore(new File(Host.context.getFilesDir(), name + ".rms"));
        if (!s.file.exists()) {
            if (!create) throw new RecordStoreException("not found: " + name);
            s.save();
            return s;
        }
        try (DataInputStream in = new DataInputStream(new FileInputStream(s.file))) {
            for (int n = in.readInt(); n > 0; n--) {
                byte[] r = new byte[in.readInt()];
                in.readFully(r);
                s.records.add(r);
            }
        } catch (IOException e) {
            throw new RecordStoreException(e.toString());
        }
        return s;
    }
    private void save() throws RecordStoreException {
        File tmp = new File(file.getPath() + ".tmp");
        try {
            try (FileOutputStream f = new FileOutputStream(tmp); DataOutputStream out = new DataOutputStream(f)) {
                out.writeInt(records.size());
                for (byte[] r : records) {
                    out.writeInt(r.length);
                    out.write(r);
                }
                out.flush();
                f.getFD().sync();
            }
            if (!tmp.renameTo(file)) throw new IOException("rename failed");
        } catch (IOException e) {
            throw new RecordStoreException(e.toString());
        }
    }
    private static byte[] slice(byte[] data, int off, int len) {
        byte[] r = new byte[len];
        if (len > 0) System.arraycopy(data, off, r, 0, len);
        return r;
    }
    public int getNumRecords() { return records.size(); }
    public int addRecord(byte[] data, int off, int len) throws RecordStoreException {
        records.add(slice(data, off, len));
        save();
        return records.size();
    }
    public void setRecord(int id, byte[] data, int off, int len) throws RecordStoreException {
        records.set(id - 1, slice(data, off, len));
        save();
    }
    public byte[] getRecord(int id) { return records.get(id - 1).clone(); }
    public void closeRecordStore() { }
}
