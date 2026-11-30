package conf;

import java.io.*;

/** Board only (not part of Conform): file contents must survive writes and reads of any size and alignment. */
public class FileIo {
    static int seed = 12345;
    static int rnd(int n) { seed = seed * 1103515245 + 12345; return ((seed >>> 8) & 0x7FFFFF) % n; }

    public static void main(String[] args) throws IOException {
        test("1:/j2me/fileio.tmp", 12);             // SD card
        test("/fileio.tmp", 4);                     // internal flash
        System.out.println("[fileio] end");
    }

    static void test(String path, int rounds) throws IOException {
        int bad = 0;
        for (int round = 0; round < rounds; round++) {
            byte[] all = new byte[200000];
            int n = 0;
            FileOutputStream out = new FileOutputStream(path);
            while (n < all.length - 70000) {
                int len = (rnd(3) == 0) ? rnd(200) : (rnd(2) == 0) ? rnd(5000) : rnd(60000);
                byte[] b = new byte[len];
                for (int i = 0; i < len; i++) { b[i] = (byte) rnd(256); all[n + i] = b[i]; }
                out.write(b);
                n += len;
            }
            out.close();
            FileInputStream in = new FileInputStream(path);
            int pos = 0;
            byte[] buf = new byte[70000];
            while (true) {
                int want = (rnd(3) == 0) ? 1 + rnd(200) : (rnd(2) == 0) ? 1 + rnd(5000) : 1 + rnd(69000);
                int got = in.read(buf, 0, want);
                if (got <= 0) break;
                for (int i = 0; i < got; i++) if (buf[i] != all[pos + i]) { bad++; break; }
                pos += got;
            }
            in.close();
            if (pos != n) bad++;
        }
        new File(path).delete();
        System.out.println("[fileio] " + path + " " + (bad == 0 ? "OK" : "FAILED: " + bad));
    }
}
