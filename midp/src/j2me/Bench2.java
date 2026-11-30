package j2me;

import java.util.Hashtable;
import java.util.Random;
import java.util.Vector;

/* Macro benchmark: game-like workloads, one method each (so they are compiled the way a game's methods
 * are). Started with "!run /lib/midp.jar j2me/Bench2 [jit threshold]". Prints ms per test, a checksum
 * (must not depend on the JIT) and the geometric mean of the speeds relative to fixed reference times. */
public class Bench2 {
    interface T { int run(); }

    static final int[] SIN = new int[1024];
    static int[] zbuf = new int[64 * 64];

    /* fixed-point 3D: rotate and project a point cloud, the inner loop of every J2ME 3D engine */
    static int rot3d() {
        int[] px = new int[300], py = new int[300], pz = new int[300], ox = new int[300], oy = new int[300];
        for (int i = 0; i < 300; i++) { px[i] = (i * 37) % 2000 - 1000; py[i] = (i * 91) % 2000 - 1000; pz[i] = (i * 53) % 2000 - 1000; }
        int h = 0;
        for (int f = 0; f < 60; f++) {
            int sa = SIN[(f * 5) & 1023], ca = SIN[(f * 5 + 256) & 1023], sb = SIN[(f * 3) & 1023], cb = SIN[(f * 3 + 256) & 1023];
            for (int i = 0; i < 300; i++) {
                int x = px[i], y = py[i], z = pz[i];
                int x1 = (x * ca - z * sa) >> 12, z1 = (x * sa + z * ca) >> 12;
                int y2 = (y * cb - z1 * sb) >> 12, z2 = ((y * sb + z1 * cb) >> 12) + 4096;
                if (z2 < 16) z2 = 16;
                ox[i] = (x1 << 8) / z2 + 120;
                oy[i] = (y2 << 8) / z2 + 160;
            }
            for (int i = 0; i < 300; i++) h = h * 31 + ox[i] * 7 + oy[i];
        }
        return h;
    }

    /* software rasterizer into an int[] frame: textured spans */
    static int spans() {
        int[] fb = new int[128 * 128], tex = new int[64 * 64];
        for (int i = 0; i < tex.length; i++) tex[i] = i * 0x010305;
        int h = 0;
        for (int f = 0; f < 12; f++) {
            int u0 = f << 14, v0 = f << 13;
            for (int y = 0; y < 128; y++) {
                int u = u0 + y * 900, v = v0 + y * 400, p = y * 128;
                for (int x = 0; x < 128; x++) {
                    fb[p++] = tex[((v >> 10) & 63) * 64 + ((u >> 10) & 63)];
                    u += 700; v += 300;
                }
            }
            h = h * 31 + fb[f * 100];
        }
        return h;
    }

    /* tile map scroll + collision, byte arrays and 2D arrays */
    static int tiles() {
        byte[][] map = new byte[64][64];
        for (int y = 0; y < 64; y++) for (int x = 0; x < 64; x++) map[y][x] = (byte) ((x * y + x) & 15);
        int h = 0;
        for (int f = 0; f < 150; f++) {
            int cx = f % 40, cy = (f * 3) % 40;
            for (int y = 0; y < 20; y++) {
                byte[] row = map[cy + y];
                for (int x = 0; x < 16; x++) {
                    int t = row[cx + x];
                    if (t == 0) continue;
                    if (t < 4) h += t; else if (t < 9) h ^= t << (x & 7); else h -= t;
                }
            }
        }
        return h;
    }

    static class Ent { int x, y, vx, vy, hp, type; Ent next; boolean alive = true; void step() { x += vx; y += vy; if (x < 0 || x > 10000) vx = -vx; if (y < 0 || y > 10000) vy = -vy; } int value() { return hp; } }
    static class Boss extends Ent { void step() { super.step(); hp++; } int value() { return hp * 2; } }
    static class Shot extends Ent { void step() { x += vx * 2; if (x > 10000) x = 0; } }

    /* entity update: virtual calls, fields, Vector and linked list */
    static int entities() {
        Vector v = new Vector();
        Ent list = null;
        for (int i = 0; i < 60; i++) {
            Ent e = i % 7 == 0 ? new Boss() : i % 3 == 0 ? new Shot() : new Ent();
            e.x = i * 100; e.y = i * 57; e.vx = i % 11 - 5; e.vy = i % 5 - 2; e.hp = i; e.next = list;
            list = e;
            v.addElement(e);
        }
        int h = 0;
        for (int f = 0; f < 120; f++) {
            for (int i = 0; i < v.size(); i++) { Ent e = (Ent) v.elementAt(i); if (e.alive) e.step(); }
            for (Ent e = list; e != null; e = e.next) h += e.value() + (e.x ^ e.y);
            for (Ent a = list; a != null; a = a.next) if ((a.x >> 9) == (f & 15)) h ^= a.y;
        }
        return h;
    }

    /* LZ-style decompression of a resource */
    static int lz() {
        byte[] in = new byte[4096], out = new byte[40000];
        Random r = new Random(5);
        for (int i = 0; i < in.length; i++) in[i] = (byte) r.nextInt();
        int h = 0;
        for (int pass = 0; pass < 3; pass++) {
            int ip = 0, op = 0;
            while (ip < in.length - 3 && op < out.length - 300) {
                int c = in[ip++] & 0xFF;
                if (c < 160) { int n = (c & 7) + 1; while (n-- > 0 && ip < in.length) out[op++] = in[ip++]; }
                else {
                    int off = ((c & 31) << 8 | (in[ip++] & 0xFF)) + 1, n = (in[ip++] & 0x3F) + 3;
                    if (off > op) off = op == 0 ? 1 : op;
                    if (op == 0) { out[op++] = 1; continue; }
                    while (n-- > 0) { out[op] = out[op - off]; op++; }
                }
            }
            for (int i = 0; i < op; i += 7) h = h * 33 + out[i];
        }
        return h;
    }

    static int partition(int[] a, int lo, int hi) { int p = a[hi], i = lo - 1; for (int j = lo; j < hi; j++) if (a[j] <= p) { i++; int t = a[i]; a[i] = a[j]; a[j] = t; } int t = a[i + 1]; a[i + 1] = a[hi]; a[hi] = t; return i + 1; }
    static void quick(int[] a, int lo, int hi) { if (lo < hi) { int p = partition(a, lo, hi); quick(a, lo, p - 1); quick(a, p + 1, hi); } }
    static int sort() { int[] a = new int[4000]; int s = 12345; for (int i = 0; i < a.length; i++) { s = s * 1103515245 + 12345; a[i] = s >> 8; } quick(a, 0, a.length - 1); return a[100] ^ a[2000] ^ a[3999]; }

    static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
    static int calls() { return fib(20); }

    /* HUD text and parsing: StringBuffer, substring, indexOf, parseInt */
    static int strings() {
        int h = 0;
        for (int i = 0; i < 250; i++) {
            String s = "Score: " + i * 37 + " Lives: " + (i % 5) + " Level " + (i / 10);
            int a = s.indexOf(' '), b = s.indexOf(" Lives");
            h += Integer.parseInt(s.substring(a + 1, b));
            for (int k = 0; k < s.length(); k++) h = h * 31 + s.charAt(k);
        }
        return h;
    }

    static int hash() {
        Hashtable t = new Hashtable();
        String[] keys = new String[64];
        for (int i = 0; i < 64; i++) keys[i] = "key" + i;
        int h = 0;
        for (int i = 0; i < 3000; i++) { t.put(keys[i & 63], keys[(i * 7) & 63]); Object o = t.get(keys[(i * 5) & 63]); if (o != null) h += ((String) o).length(); }
        return h;
    }

    static int alloc() { int h = 0; Ent keep = null; for (int i = 0; i < 12000; i++) { Ent e = new Ent(); e.x = i; e.hp = i & 15; int[] b = new int[(i & 7) + 1]; b[0] = i; if ((i & 255) == 0) { e.next = keep; keep = e; } h += e.hp + b[0]; } while (keep != null) { h ^= keep.x; keep = keep.next; } return h; }

    static int state, score;
    static int machine() {
        state = 0; score = 0;
        for (int i = 0; i < 40000; i++) {
            switch (state) {
                case 0: score += i & 3; state = (i & 7) == 0 ? 4 : 1; break;
                case 1: score ^= i; state = 2; break;
                case 2: score += 7; state = (i & 1) == 0 ? 3 : 5; break;
                case 3: score -= i >> 3; state = 0; break;
                case 4: score <<= 1; state = 1; break;
                default: score++; state = 0;
            }
        }
        return score;
    }

    static int floats() { float x = 1, y = 0, vx = 0.01f, vy = 0.5f; int h = 0; for (int i = 0; i < 20000; i++) { float r = x * x + y * y + 0.5f; float k = 1.0f / r; vx -= x * k * 0.01f; vy -= y * k * 0.01f; x += vx * 0.01f; y += vy * 0.01f; if ((i & 1023) == 0) h = h * 31 + (int) (x * 1000) + (int) (y * 1000); } return h; }
    static int longs() { long s = 88172645463325252L, m = 0; for (int i = 0; i < 30000; i++) { s ^= s << 13; s ^= s >>> 7; s ^= s << 17; m += (s & 0xFFFF) * i; if ((m & 1) == 0) m >>= 1; } return (int) (m ^ (m >>> 32)); }
    static int exc() { int n = 0; int[] a = new int[8]; for (int i = 0; i < 400; i++) try { n += a[i & 15]; n++; } catch (ArrayIndexOutOfBoundsException e) { n += 3; } return n; }
    static synchronized int sy(int v) { return v + 1; }
    static int sync() { int n = 0; Object o = new Object(); for (int i = 0; i < 20000; i++) { n = sy(n); synchronized (o) { n ^= i; } } return n; }

    static final String[] NAMES = { "rot3d", "spans", "tiles", "entities", "lz", "sort", "calls", "strings", "hash", "alloc", "machine", "floats", "longs", "exc", "sync" };
    /* reference times (ms per round): roughly the interpreter's, only to make a mean possible */
    static final int[] REF = { 900, 3300, 800, 1100, 900, 900, 260, 900, 420, 160, 260, 400, 400, 130, 200 };

    static T get(int i) {
        switch (i) {
            case 0: return new T() { public int run() { return rot3d(); } };
            case 1: return new T() { public int run() { return spans(); } };
            case 2: return new T() { public int run() { return tiles(); } };
            case 3: return new T() { public int run() { return entities(); } };
            case 4: return new T() { public int run() { return lz(); } };
            case 5: return new T() { public int run() { return sort(); } };
            case 6: return new T() { public int run() { return calls(); } };
            case 7: return new T() { public int run() { return strings(); } };
            case 8: return new T() { public int run() { return hash(); } };
            case 9: return new T() { public int run() { return alloc(); } };
            case 10: return new T() { public int run() { return machine(); } };
            case 11: return new T() { public int run() { return floats(); } };
            case 12: return new T() { public int run() { return longs(); } };
            case 13: return new T() { public int run() { return exc(); } };
            default: return new T() { public int run() { return sync(); } };
        }
    }

    public static void main(String[] args) {
        for (int i = 0; i < 1024; i++) SIN[i] = (int) (Math.sin(i * 6.283185307179586 / 1024) * 4096);
        System.out.println("[bench2] start");
        String only = board.Sys.runArg();                           // "!run ... j2me/Bench2 1500 alloc": one test, for ever
        for (int i = 0; only != null && i < NAMES.length; i++)
            if (NAMES[i].equals(only)) { System.out.println("[bench2] looping " + only); T t = get(i); while (true) t.run(); }
        double geo = 0;
        int sum = 0;
        for (int i = 0; i < NAMES.length; i++) {
            T t = get(i);
            int check = t.run();                                    // warm up: gets it compiled
            for (int k = 0; k < 2; k++) if (t.run() != check) System.out.println("[bench2] " + NAMES[i] + " NOT REPEATABLE");
            long t0 = System.nanoTime(), t1;
            int n = 0;
            do { if (t.run() != check) System.out.println("[bench2] " + NAMES[i] + " NOT REPEATABLE"); n++; t1 = System.nanoTime(); } while (t1 - t0 < 400000000L);
            int us = (int) ((t1 - t0) / n / 1000);
            String nm = NAMES[i];
            while (nm.length() < 9) nm += " ";
            System.out.println("[bench2] " + nm + " " + us / 1000 + "." + (us / 100 % 10) + (us / 10 % 10) + " ms  check " + Integer.toHexString(check));
            geo += Math.log((double) REF[i] * 1000 / us);
            sum = sum * 31 + check;
        }
        System.out.println("[bench2] SCORE " + (int) (Math.exp(geo / NAMES.length) * 100) + "  check " + Integer.toHexString(sum));
        System.out.println("[bench2] done");
        while (true) { try { Thread.sleep(1000); } catch (InterruptedException e) {} }
    }
}
