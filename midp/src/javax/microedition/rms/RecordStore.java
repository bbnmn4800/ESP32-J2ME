package javax.microedition.rms;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.util.Hashtable;
import java.util.Vector;

/* MIDP 2.0 RecordStore, persisted per MIDlet suite in board.Sys.saveDir()
 * (<SD>/saves/<vendor_suite>/<store>.rms, or /saves/... on the internal flash without a card).
 *
 * Every modification is written through to the file at once (new file, then rename), so saves
 * survive a power cut or leaving the game with the soft key. File format (big-endian):
 *   "RMS2" | UTF name | int version | long lastModified | int nextId | int count
 *   | count * (int id | int length | bytes)
 */
public class RecordStore {
    public static final int AUTHMODE_PRIVATE = 0, AUTHMODE_ANY = 1;

    private static final Hashtable<String, RecordStore> OPEN = new Hashtable<>();
    private static final int MAGIC = 0x524D5332;   // "RMS2"

    private final String name;
    private final String file;
    private final Vector<Rec> recs = new Vector<>();   // ascending id
    private final Vector<RecordListener> listeners = new Vector<>();
    private int nextId = 1;
    private int version = 0;
    private long lastModified = System.currentTimeMillis();
    private int openCount;

    static final class Rec {
        final int id; byte[] data;
        Rec(int id, byte[] data) { this.id = id; this.data = data; }
    }

    private RecordStore(String name) {
        this.name = name;
        this.file = board.Sys.saveDir() + board.Sys.safeName(name) + ".rms";
    }

    /* ---- opening / deleting ---- */
    public static RecordStore openRecordStore(String name, boolean createIfNecessary) throws RecordStoreException {
        checkName(name);
        synchronized (OPEN) {
            RecordStore rs = OPEN.get(name);
            if (rs == null) {
                rs = new RecordStore(name);
                if (!rs.load()) {
                    if (!createIfNecessary) throw new RecordStoreNotFoundException(name);
                    rs.save();
                    System.out.println("[rms] created " + rs.file);
                }
                OPEN.put(name, rs);
            }
            rs.openCount++;
            return rs;
        }
    }

    public static RecordStore openRecordStore(String name, boolean createIfNecessary, int authmode, boolean writable)
            throws RecordStoreException {
        return openRecordStore(name, createIfNecessary);
    }

    public static RecordStore openRecordStore(String name, String vendorName, String suiteName) throws RecordStoreException {
        return openRecordStore(name, false);       // sharing between suites: only our own suite
    }

    public static void deleteRecordStore(String name) throws RecordStoreException {
        checkName(name);
        synchronized (OPEN) {
            RecordStore rs = OPEN.get(name);
            if (rs != null && rs.openCount > 0) throw new RecordStoreException("record store is open: " + name);
            OPEN.remove(name);
            File f = new File(board.Sys.saveDir() + board.Sys.safeName(name) + ".rms");
            if (!f.exists()) throw new RecordStoreNotFoundException(name);
            f.delete();
            System.out.println("[rms] deleted " + name);
        }
    }

    public static String[] listRecordStores() {
        String[] files = new File(board.Sys.saveDir()).list();
        if (files == null) return null;
        Vector<String> names = new Vector<>();
        for (int i = 0; i < files.length; i++) {
            if (files[i] == null || !files[i].endsWith(".rms")) continue;
            String n = readName(board.Sys.saveDir() + files[i]);
            if (n != null) names.addElement(n);
        }
        if (names.isEmpty()) return null;
        String[] r = new String[names.size()];
        names.copyInto(r);
        return r;
    }

    private static void checkName(String name) {
        if (name == null) throw new NullPointerException();
        if (name.length() < 1 || name.length() > 32) throw new IllegalArgumentException("bad record store name");
    }

    public void closeRecordStore() throws RecordStoreNotOpenException, RecordStoreException {
        synchronized (OPEN) {
            ensureOpen();
            if (--openCount == 0) {
                listeners.removeAllElements();
                OPEN.remove(name);
            }
        }
    }

    public void setMode(int authmode, boolean writable) throws RecordStoreException { ensureOpen(); }

    /* ---- records ---- */
    public synchronized int addRecord(byte[] data, int offset, int numBytes) throws RecordStoreException {
        ensureOpen();
        byte[] rec = copy(data, offset, numBytes);
        int id = nextId++;
        recs.addElement(new Rec(id, rec));
        changed();
        for (int i = 0; i < listeners.size(); i++) listeners.elementAt(i).recordAdded(this, id);
        return id;
    }

    public synchronized byte[] getRecord(int recordId) throws RecordStoreException {
        Rec r = find(recordId);
        if (r.data.length == 0) return null;        // MIDP: zero-length record -> null
        byte[] c = new byte[r.data.length];
        System.arraycopy(r.data, 0, c, 0, c.length);
        return c;
    }

    public synchronized int getRecord(int recordId, byte[] buffer, int offset) throws RecordStoreException {
        Rec r = find(recordId);
        System.arraycopy(r.data, 0, buffer, offset, r.data.length);   // throws AIOOBE like MIDP
        return r.data.length;
    }

    public synchronized void setRecord(int recordId, byte[] newData, int offset, int numBytes) throws RecordStoreException {
        Rec r = find(recordId);
        r.data = copy(newData, offset, numBytes);
        changed();
        for (int i = 0; i < listeners.size(); i++) listeners.elementAt(i).recordChanged(this, recordId);
    }

    public synchronized void deleteRecord(int recordId) throws RecordStoreException {
        Rec r = find(recordId);
        recs.removeElement(r);
        changed();
        for (int i = 0; i < listeners.size(); i++) listeners.elementAt(i).recordDeleted(this, recordId);
    }

    public synchronized int getRecordSize(int recordId) throws RecordStoreException { return find(recordId).data.length; }
    public synchronized int getNumRecords() throws RecordStoreNotOpenException { ensureOpen(); return recs.size(); }
    public synchronized int getNextRecordID() throws RecordStoreException { ensureOpen(); return nextId; }
    public synchronized long getLastModified() throws RecordStoreNotOpenException { ensureOpen(); return lastModified; }
    public synchronized int getVersion() throws RecordStoreNotOpenException { ensureOpen(); return version; }
    public String getName() throws RecordStoreNotOpenException { ensureOpen(); return name; }

    public synchronized int getSize() throws RecordStoreNotOpenException {
        ensureOpen();
        int s = 64 + name.length();
        for (int i = 0; i < recs.size(); i++) s += 8 + recs.elementAt(i).data.length;
        return s;
    }

    public int getSizeAvailable() throws RecordStoreNotOpenException { ensureOpen(); return 4 * 1024 * 1024; }

    public void addRecordListener(RecordListener l) { if (l != null && !listeners.contains(l)) listeners.addElement(l); }
    public void removeRecordListener(RecordListener l) { listeners.removeElement(l); }

    public RecordEnumeration enumerateRecords(RecordFilter filter, RecordComparator comparator, boolean keepUpdated)
            throws RecordStoreNotOpenException {
        ensureOpen();
        return new Enum(this, filter, comparator, keepUpdated);
    }

    /* ---- internals ---- */
    private void ensureOpen() throws RecordStoreNotOpenException {
        if (openCount <= 0) throw new RecordStoreNotOpenException(name);
    }

    private Rec find(int id) throws RecordStoreException {
        ensureOpen();
        for (int i = 0; i < recs.size(); i++) {
            Rec r = recs.elementAt(i);
            if (r.id == id) return r;
        }
        throw new InvalidRecordIDException("id " + id);
    }

    private static byte[] copy(byte[] data, int offset, int n) {
        if (n < 0) throw new ArrayIndexOutOfBoundsException();
        byte[] r = new byte[n];
        if (n > 0) {
            if (data == null) throw new NullPointerException();
            System.arraycopy(data, offset, r, 0, n);
        }
        return r;
    }

    private void changed() throws RecordStoreException {
        version++;
        lastModified = System.currentTimeMillis();
        save();
    }

    synchronized int[] ids() {
        int[] r = new int[recs.size()];
        for (int i = 0; i < r.length; i++) r[i] = recs.elementAt(i).id;
        return r;
    }

    synchronized byte[] dataOf(int id) {
        for (int i = 0; i < recs.size(); i++) if (recs.elementAt(i).id == id) return recs.elementAt(i).data;
        return null;
    }

    private void save() throws RecordStoreException {
        String tmp = file + ".tmp";
        try {
            DataOutputStream out = new DataOutputStream(new FileOutputStream(tmp));
            out.writeInt(MAGIC);
            out.writeUTF(name);
            out.writeInt(version);
            out.writeLong(lastModified);
            out.writeInt(nextId);
            out.writeInt(recs.size());
            for (int i = 0; i < recs.size(); i++) {
                Rec r = recs.elementAt(i);
                out.writeInt(r.id);
                out.writeInt(r.data.length);
                out.write(r.data, 0, r.data.length);
            }
            out.close();
            File f = new File(file);
            if (f.exists()) f.delete();
            if (!new File(tmp).renameTo(f)) throw new java.io.IOException("rename failed");
        } catch (java.io.IOException e) {
            System.out.println("[rms] SAVE FAILED " + file + ": " + e);
            throw new RecordStoreFullException("cannot write " + file + ": " + e.getMessage());
        }
    }

    private boolean load() {
        File f = new File(file);
        if (!f.exists()) {
            File t = new File(file + ".tmp");       // power was lost between write and rename
            if (!t.exists() || !t.renameTo(f)) return false;
        }
        try {
            DataInputStream in = new DataInputStream(new FileInputStream(file));
            try {
                if (in.readInt() != MAGIC) throw new java.io.IOException("bad magic");
                in.readUTF();
                version = in.readInt();
                lastModified = in.readLong();
                nextId = in.readInt();
                int n = in.readInt();
                for (int i = 0; i < n; i++) {
                    int id = in.readInt();
                    byte[] d = new byte[in.readInt()];
                    in.readFully(d);
                    recs.addElement(new Rec(id, d));
                }
            } finally {
                in.close();
            }
            System.out.println("[rms] loaded " + file + " (" + recs.size() + " records)");
            return true;
        } catch (Exception e) {
            System.out.println("[rms] unreadable " + file + ": " + e + " - starting empty");
            recs.removeAllElements();
            nextId = 1;
            return true;                            // the store exists; don't pretend it doesn't
        }
    }

    private static String readName(String path) {
        try {
            DataInputStream in = new DataInputStream(new FileInputStream(path));
            try {
                if (in.readInt() != MAGIC) return null;
                return in.readUTF();
            } finally { in.close(); }
        } catch (Exception e) { return null; }
    }

    /* ---- RecordEnumeration ---- */
    static final class Enum implements RecordEnumeration {
        private RecordStore rs;
        private final RecordFilter filter;
        private final RecordComparator comparator;
        private boolean keep;
        private int[] ids;
        private int cur = -1;                       // index of the current record, -1 = before first

        Enum(RecordStore rs, RecordFilter f, RecordComparator c, boolean keep) {
            this.rs = rs; this.filter = f; this.comparator = c; this.keep = keep;
            rebuild();
        }

        public void rebuild() {
            if (rs == null) throw new IllegalStateException();
            int[] all = rs.ids();
            int[] sel = new int[all.length];
            int n = 0;
            for (int i = 0; i < all.length; i++)
                if (filter == null || filter.matches(rs.dataOf(all[i]))) sel[n++] = all[i];
            if (comparator != null) {                // insertion sort (record counts are small)
                for (int i = 1; i < n; i++) {
                    int k = sel[i];
                    byte[] kd = rs.dataOf(k);
                    int j = i - 1;
                    while (j >= 0 && comparator.compare(rs.dataOf(sel[j]), kd) == RecordComparator.FOLLOWS) { sel[j + 1] = sel[j]; j--; }
                    sel[j + 1] = k;
                }
            }
            int[] r = new int[n];
            System.arraycopy(sel, 0, r, 0, n);
            int curId = (ids != null && cur >= 0 && cur < ids.length) ? ids[cur] : -1;
            ids = r;
            if (curId >= 0) {
                cur = -1;
                for (int i = 0; i < n; i++) if (ids[i] == curId) cur = i;
            }
        }

        private void refresh() { if (keep && rs != null) rebuild(); }
        private void live() { if (rs == null) throw new IllegalStateException("destroyed"); }

        public int numRecords() { live(); refresh(); return ids.length; }
        public boolean hasNextElement() { live(); refresh(); return cur + 1 < ids.length; }
        public boolean hasPreviousElement() { live(); refresh(); return cur == -1 ? ids.length > 0 : cur > 0; }

        public int nextRecordId() throws InvalidRecordIDException {
            live(); refresh();
            if (cur + 1 >= ids.length) throw new InvalidRecordIDException("no next record");
            return ids[++cur];
        }

        public int previousRecordId() throws InvalidRecordIDException {
            live(); refresh();
            if (cur == -1) cur = ids.length;         // after reset, "previous" is the last record
            if (cur <= 0) throw new InvalidRecordIDException("no previous record");
            return ids[--cur];
        }

        public byte[] nextRecord() throws InvalidRecordIDException, RecordStoreNotOpenException, RecordStoreException {
            return rs.getRecord(nextRecordId());
        }

        public byte[] previousRecord() throws InvalidRecordIDException, RecordStoreNotOpenException, RecordStoreException {
            return rs.getRecord(previousRecordId());
        }

        public void reset() { live(); cur = -1; }
        public void keepUpdated(boolean k) { live(); keep = k; if (k) rebuild(); }
        public boolean isKeptUpdated() { return keep; }
        public void destroy() { rs = null; ids = new int[0]; }
    }
}
