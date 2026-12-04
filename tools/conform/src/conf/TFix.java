package conf;

import java.io.*;
import java.util.Arrays;

/* Bugs that upstream FlintJVM / FlintJDK fixed after this VM was forked (June 2026) and that were ported here.
 * Written so that the unfixed VM gives different results instead of hanging. */
public class TFix implements Conform.Test {
    public void run() throws Throwable {
        /* each part on its own: one that throws must not hide the others */
        for (int part = 0; part < 5; part++) {
            try { part(part); }
            catch (Throwable t) { Conform.show("fix.part" + part + ".threw", Conform.ex(t) + " " + t.getMessage()); }
        }
    }

    static void part(int part) throws Throwable {
        if (part == 0) {
            /* Arrays.copyOfRange returned the whole array when the range started at 0 or ended at the end */
            int[] a = new int[10];
            for (int i = 0; i < 10; i++) a[i] = i * 3;
            int[] p = Arrays.copyOfRange(a, 0, 4), q = Arrays.copyOfRange(a, 6, 10), w = Arrays.copyOfRange(a, 0, 10), x = Arrays.copyOfRange(a, 8, 13);
            Conform.show("fix.range.int", p.length + "," + q.length + "," + w.length + "," + x.length + "," + p[3] + "," + q[0] + "," + x[1] + "," + x[4] + "," + (w != a));
            Conform.show("fix.range.prim", Arrays.copyOfRange(new byte[] { 1, 2, 3, 4, 5 }, 0, 2).length + "," + Arrays.copyOfRange(new short[5], 0, 3).length + ","
                + Arrays.copyOfRange(new long[5], 1, 5).length + "," + Arrays.copyOfRange(new char[5], 0, 1).length + "," + Arrays.copyOfRange(new float[5], 0, 4).length + ","
                + Arrays.copyOfRange(new double[5], 2, 5).length + "," + Arrays.copyOfRange(new boolean[5], 0, 2).length);
            Object[] objs = Arrays.copyOfRange(new Object[] { "a", "b", "c" }, 1, 3);
            Conform.show("fix.range.obj", objs.length + "," + objs[0]);
            String[] strs = Arrays.copyOfRange(new String[] { "a", "b", "c" }, 0, 2);
            Conform.show("fix.range.str", strs.length + "," + strs[1] + "," + strs.getClass().getName());
        }
        if (part == 4) {
            /* Class.getComponentType returned the array class itself */
            Conform.show("fix.component", String[].class.getComponentType().getName() + "," + int[].class.getComponentType().getName() + ","
                + int[][].class.getComponentType().getName() + "," + Object[][].class.getComponentType().getName() + "," + (String.class.getComponentType() == null)
                + "," + String[][].class.getTypeName());
        }
        if (part == 1) {
            /* InputStream.readAllBytes of a stream that is not a file (game resources come this way): used copyOfRange */
            StringBuffer r = new StringBuffer();
            int[] sizes = { 0, 5, 100, 8191, 8192, 8193, 20000 };
            for (int k = 0; k < sizes.length; k++) {
                final byte[] src = new byte[sizes[k]];
                for (int i = 0; i < src.length; i++) src[i] = (byte) (i * 7 + k);
                InputStream plain = new InputStream() {          /* only the basic reads: InputStream's own readAllBytes */
                    int pos;
                    public int read() { return pos < src.length ? src[pos++] & 0xFF : -1; }
                    public int read(byte[] b, int off, int len) {
                        if (len == 0) return 0;
                        if (pos >= src.length) return -1;
                        int n = Math.min(len, Math.min(src.length - pos, 3000));
                        System.arraycopy(src, pos, b, off, n);
                        pos += n;
                        return n;
                    }
                };
                byte[] got = plain.readAllBytes();
                byte[] got2 = new ByteArrayInputStream(src).readAllBytes();
                boolean same = got.length == src.length && got2.length == src.length;
                for (int i = 0; same && i < src.length; i++) same = got[i] == src[i] && got2[i] == src[i];
                r.append(got.length).append('/').append(got2.length).append(same ? "ok " : "BAD ");
            }
            Conform.show("fix.readall", r.toString());
        }
        if (part == 2) {
            /* FileInputStream.read returned 0 instead of -1 at the end of the file */
            String tmp = System.getProperty("java.io.tmpdir");
            String dir = (tmp == null) ? "1:/j2me/" : tmp + "/";        /* the board: the SD card */
            String path = dir + "conf_fix.tmp";
            FileOutputStream out = new FileOutputStream(path);
            out.write(new byte[] { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 });
            out.close();
            FileInputStream in = new FileInputStream(path);
            byte[] b4 = new byte[4];
            Conform.show("fix.eof", in.read(b4) + "," + in.read(b4) + "," + in.read(b4, 0, 4) + "," + b4[1] + "," + in.read(b4) + "," + in.read(b4, 0, 0) + "," + in.read());
            in.close();
            in = new FileInputStream(path);                   /* readFully of a cut-off file: EOFException, not an endless loop */
            byte[] want = new byte[16];
            int n = 0, spins = 0;
            String res = "short";
            while (n < want.length) {
                int c = in.read(want, n, want.length - n);
                if (c < 0) { res = "eof"; break; }
                if (++spins > 100) { res = "spins"; break; }
                n += c;
            }
            in.close();
            Conform.show("fix.cutoff", res + "," + n);

            /* File.isDirectory was !isFile(): true for paths that do not exist */
            File f = new File(path), none = new File(dir + "conf_fix_missing"), d = new File(dir.substring(0, dir.length() - 1));
            Conform.show("fix.isdir", f.isDirectory() + "," + f.isFile() + "," + none.isDirectory() + "," + none.exists() + "," + d.isDirectory());
            Conform.show("fix.delete", f.delete() + "," + f.exists());
        }
        if (part == 3) {
            /* the VM's name table copied whole strings when it was given a part of one (here: primitive class names) */
            Conform.show("fix.prim", Integer.TYPE.getName() + "," + Long.TYPE.getName() + "," + Character.TYPE.getName() + "," + Boolean.TYPE.getName()
                + "," + (Integer.TYPE == int.class) + "," + int[].class.getName() + "," + Integer.TYPE.isPrimitive());
        }
    }
}
