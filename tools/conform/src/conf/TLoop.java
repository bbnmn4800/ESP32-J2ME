package conf;

/** Loops: what the compiler keeps in registers, hoists, rotates or folds must not be observable. */
public class TLoop implements Conform.Test {
    static int calls;
    static int tick(int v) { calls++; return v + 1; }
    static int[] global;
    int fld;

    static int fill(int[] a, int n) { int i = 0; for (; i < n; i++) a[i] = i * 7 + 3; return i; }
    static int sum(int[] a) { int s = 0; for (int i = 0; i < a.length; i++) s += a[i]; return s; }
    static int sumDown(int[] a) { int s = 0; for (int i = a.length; --i >= 0; ) s = s * 3 + a[i]; return s; }
    static int countdown(int n) { int s = 0; while (n-- > 0) s += n ^ 5; return s + n; }
    static int copy(byte[] a, byte[] b) { int i = 0, j = 0; while (i < a.length && j < b.length) b[j++] = a[i++]; return i * 1000 + j; }
    static int consts(int n) { int s = 0; for (int i = 0; i < 300; i++) { if (i == 77) s += 1000; s += i * 1234; if (s > 100000) s -= 99999; } for (int i = 0; i < 40000; i += 777) s ^= i; return s + n; }
    static int swap(int[] a, int[] b) { int s = 0; for (int i = 0; i < 64; i++) { int[] t = a; a = b; b = t; s = s * 31 + a[i & 7] - b[(i + 1) & 3]; } return s; }
    static int lens(int[] a, int[] b) { int s = 0; for (int i = 0; i < a.length; i++) { s += a.length * 3 + b.length; if (i < b.length) s += b[i]; } return s; }
    static int wide(long n) { int s = 0; for (long i = 0; i < n; i++) { s += (int) i; s ^= (int) (i >> 3); } return s; }
    static float fl(float[] a, int n) { float s = 0, k = 0.5f; for (int i = 0; i < n; i++) { float v = a[i & 15]; s += v * k; k = k * 0.99f + 0.01f; if (s > 1000f) s -= 1000f; a[(i + 1) & 15] = s * 0.25f - v; } return s; }
    static int nested(int n) { int s = 0; for (int i = 0; i < n; i++) for (int j = i; j < n; j++) { if ((j & 3) == 2) continue; if (j > i + 9) break; s += i * j; } return s; }
    static int exits(int[] a, int k) { int i = 0, n = 0; while (true) { if (i >= a.length) return n * 2; if (a[i] == k) return i; n += a[i]; i++; } }
    static int dowhile(int n) { int s = 1; do { s = s * 5 + n; n -= 3; } while (n > 0); return s + n; }
    static int sw(int n) { int s = 0; for (int i = 0; i < n; i++) switch (i % 5) { case 0: s += 1; break; case 1: s ^= i; case 2: s -= 2; break; case 4: continue; default: s <<= 1; s ^= s >>> 9; } return s; }
    static int calling(int[] a, int n) { int s = 0; for (int i = 0; i < n; i++) { s += tick(i); if (a != null) s += a[i % a.length]; s ^= n; } return s; }
    /* null or too short arrays in the middle of a loop: everything before must have happened */
    static int partial(int[] a, int[] b, int n) { int i = 0, s = 0; try { for (i = 0; i < n; i++) { a[i] = i + s; s += i; b[i] = s; } } catch (ArrayIndexOutOfBoundsException e) { s += 100000; } catch (NullPointerException e) { s += 200000; } return s * 100 + i; }
    static int nullAfterCall(int[] a, int n) { int i = 0, s = 0; try { for (i = 0; i < n; i++) { s += tick(i); if (i > 2) s += a[i & 1]; } } catch (NullPointerException e) { s += 777; } return s * 100 + i; }
    static int lenOfNull(int[] a) { int s = 0; try { for (int i = 0; i < 10; i++) { s++; if (s > 5) s += a.length; } } catch (NullPointerException e) { s += 5000; } return s; }
    static int divs(int n) { int s = 0; try { for (int i = n; ; i--) { s += 1000 / i; s ^= i % 7; } } catch (ArithmeticException e) { s += 31; } return s; }
    static int catching(int[] a, int n) { int s = 0; for (int i = 0; i < n; i++) { try { s += a[i]; } catch (ArrayIndexOutOfBoundsException e) { s += 2; i += 3; } finally { s ^= 1; } } return s; }
    static int globals(int n) { int s = 0; for (int i = 0; i < n; i++) { s += global[i & 7]; if (i == n / 2) global = new int[] { 9, 8, 7, 6, 5, 4, 3, 2 }; } return s; }
    int fields(int n) { for (int i = 0; i < n; i++) { fld += i; if (fld > 5000) fld -= 4999; } return fld; }
    static int chars(String s) { int h = 0; for (int i = 0; i < s.length(); i++) h = h * 31 + s.charAt(i); return h; }
    static int minmax(int n) { int lo = 1 << 30, hi = -lo, s = 0; for (int i = 0; i < n; i++) { int v = (i * 7919) % 1001 - 500; lo = Math.min(lo, v); hi = Math.max(v, hi); s += Math.abs(v) + Math.min(v, 3) - Math.max(-9, v); } return lo * 1000 + hi + s; }
    /* More locals than a loop has registers for: y = x where x has one and y does not, then x changes and y is read. */
    static int aliases(int[] a, int n) {
        int s = 0, x = 1, u = 2, v = 3, w = 4, p = 5, q = 6, r = 7, t = 8, y, z;
        for (int i = 0; i < n; i++) {
            x += a[i & 7] + x; u += x ^ u; v += u - v; w ^= v + w; p += w + p; q -= p ^ q; r += q + r; t ^= r - t;
            y = x; x = x * 3 + i; s = s * 31 + (y - x);
            z = u; u = y + v; s = s * 31 + (z ^ u);
            y = w; w++; s = s * 31 + y; y = p; p -= 100; s += y * 7; z = s; s += x + u + v + w; s ^= z >>> 3;
        }
        return s + x + u + v + w + p + q + r + t;
    }
    static int refAliases(int[] a, int[] b, int n) {
        int s = 0, x = 1, u = 2, v = 3, w = 4, p = 5, q = 6, r = 7, t = 8;
        for (int i = 0; i < n; i++) {
            x += a[0] + a[1] + a[2] + x; u += x ^ u; v += u - v; w ^= v + w; p += w + p; q -= p ^ q; r += q + r; t ^= r - t;
            int[] old = a; a = b; b = old; s = s * 31 + old[i & 7] - a[i & 7] + b.length;
        }
        return s + x + t;
    }
    static int[] ragged(int n) { int[][] g = new int[n][]; for (int i = 0; i < n; i++) { g[i] = new int[i % 5 + 1]; for (int j = 0; j < g[i].length; j++) g[i][j] = i * 10 + j; } int[] r = new int[n]; for (int i = 0; i < n; i++) { int[] row = g[i]; for (int j = 0; j < row.length; j++) r[i] += row[j]; } return r; }

    public void run() {
        int[] a = new int[500], b = new int[300], z = new int[0];
        byte[] ba = new byte[700], bb = new byte[555];
        for (int i = 0; i < ba.length; i++) ba[i] = (byte) (i * 13);
        float[] fa = new float[16];
        for (int i = 0; i < 16; i++) fa[i] = i * 0.37f - 2;
        for (int round = 0; round < 40; round++) {
            Conform.put(fill(a, a.length)); Conform.put(fill(b, b.length - round));
            Conform.put(sum(a)); Conform.put(sum(b)); Conform.put(sum(z)); Conform.put(sumDown(a)); Conform.put(sumDown(z));
            Conform.put(countdown(100 + round)); Conform.put(countdown(0)); Conform.put(countdown(-5));
            Conform.put(copy(ba, bb)); Conform.put(bb[round]); Conform.put(copy(bb, ba));
            Conform.put(consts(round)); Conform.put(swap(a, b)); Conform.put(lens(a, b)); Conform.put(lens(b, a)); Conform.put(lens(b, z));
            Conform.put(wide(100 + round)); Conform.put(fl(fa, 200 + round)); Conform.put(nested(25 + round)); Conform.put(exits(a, 24)); Conform.put(exits(a, -1));
            Conform.put(dowhile(100 - round)); Conform.put(sw(200 + round)); Conform.put(calling(a, 120)); Conform.put(calling(null, 120)); Conform.put(calls);
            Conform.put(partial(a, b, 290)); Conform.put(partial(a, b, 400)); Conform.put(partial(a, null, 10)); Conform.put(partial(null, b, 10)); Conform.put(partial(z, b, 3)); Conform.put(a[299]);
            Conform.put(nullAfterCall(a, 20)); Conform.put(nullAfterCall(null, 20)); Conform.put(lenOfNull(a)); Conform.put(lenOfNull(null));
            Conform.put(divs(200)); Conform.put(catching(a, 520)); Conform.put(catching(z, 30));
            global = new int[] { 1, 2, 3, 4, 5, 6, 7, 8 };
            Conform.put(globals(200)); Conform.put(fields(150)); Conform.put(chars("Hello, world " + round)); Conform.put(chars("Привет " + round)); Conform.put(chars(""));
            Conform.put(minmax(150)); Conform.put(sum(ragged(30 + round)));
            if (round % 8 == 7) Conform.hash("loop.round" + round);
        }
        for (int round = 0; round < 40; round++) { Conform.put(aliases(a, 100 + round)); Conform.put(refAliases(a, b, 100 + round)); }
        Conform.hash("loop.aliases");
    }
}
