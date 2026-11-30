package conf;

public class TArray implements Conform.Test {
    static int[] nul() { return null; }
    static int cnt; static int next() { return cnt++; }
    static String oob(int[] a, int i) { try { return "" + a[i]; } catch (ArrayIndexOutOfBoundsException e) { return "oob"; } catch (NullPointerException e) { return "npe"; } }
    static String store(Object[] a, Object v) { try { a[0] = v; return "ok"; } catch (ArrayStoreException e) { return "ase"; } catch (NullPointerException e) { return "npe"; } }
    static String neg(int kind, int n) {
        try {
            Object o = null;
            switch (kind) { case 0: o = new int[n]; break; case 1: o = new Object[n]; break; case 2: o = new int[2][n]; break; case 3: o = new String[n][3]; break; case 4: o = new byte[2][3][n]; break; case 5: o = new int[n][]; break; case 6: o = new long[1][n][2]; break; }
            return o == null ? "null" : "ok";
        } catch (NegativeArraySizeException e) { return "neg"; }
    }
    static String copy(Object s, int so, Object d, int dof, int n) {
        try { System.arraycopy(s, so, d, dof, n); return "ok"; }
        catch (ArrayStoreException e) { return "ase"; } catch (IndexOutOfBoundsException e) { return "oob"; } catch (NullPointerException e) { return "npe"; }
    }

    public void run() {
        boolean[] z = new boolean[10]; byte[] b = new byte[10]; short[] s = new short[10]; char[] c = new char[10]; int[] in = new int[10]; long[] l = new long[10]; float[] f = new float[10]; double[] d = new double[10]; Object[] o = new Object[10];
        for (int i = 0; i < 10; i++) { Conform.put(z[i]); Conform.put(b[i]); Conform.put(s[i]); Conform.put((int) c[i]); Conform.put(in[i]); Conform.put(l[i]); Conform.put(f[i]); Conform.put(d[i]); Conform.put(o[i] == null); } Conform.hash("array.zero");
        for (int i = 0; i < 10; i++) { z[i] = (i & 1) == 1; b[i] = (byte) (i * 60 - 200); s[i] = (short) (i * 9000 - 30000); c[i] = (char) (i * 9000); in[i] = i * 123456789; l[i] = i * 1234567890123L; f[i] = i / 3f; d[i] = -i / 7.0; o[i] = new Integer(i); }
        for (int i = 0; i < 10; i++) { Conform.put(z[i]); Conform.put(b[i]); Conform.put(s[i]); Conform.put((int) c[i]); Conform.put(in[i]); Conform.put(l[i]); Conform.put(f[i]); Conform.put(d[i]); Conform.put(((Integer) o[i]).intValue()); } Conform.hash("array.rw");
        for (int i = 0; i < 10; i++) { b[i] += 77; s[i] <<= 2; c[i] -= 1; in[i] ^= i; l[i] >>= 3; f[i] *= 2; d[i]++; Conform.put(b[i]++); Conform.put(--s[i]); Conform.put((int) c[i]--); Conform.put(in[i] = l.length); Conform.put(l[i]--); Conform.put(f[i]++); Conform.put(++d[i]); } Conform.hash("array.compound");
        cnt = 0; int[] e = new int[8]; e[next()] = next(); e[next()] += next() + 5; e[next()]++; int q = e[next()] = e[next()] = 9; Conform.put(q); for (int i = 0; i < 8; i++) Conform.put(e[i]); Conform.put(cnt); Conform.hash("array.order");
        Conform.show("array.oob", oob(e, -1) + oob(e, 8) + oob(e, Integer.MIN_VALUE) + oob(e, Integer.MAX_VALUE) + oob(nul(), 0) + oob(new int[0], 0));
        Conform.show("array.store", store(new String[1], "x") + store(new String[1], new Integer(1)) + store(new Object[1], new int[1]) + store(new Integer[1], "s") + store(new Object[1][1], new Object[2]) + store(new Object[1][1], "s") + store(new String[2], null) + store(null, "s") + store(new Number[1], new Integer(3)) + store(new Runnable[1], new Thread()) + store(new int[1][], new int[3]) + store(new int[1][], new long[3]));
        String ns = ""; for (int k = 0; k < 7; k++) ns += neg(k, -1) + neg(k, 0) + neg(k, 2) + ";"; Conform.show("array.neg", ns);
        int[][] m = new int[3][4]; for (int i = 0; i < 3; i++) for (int j = 0; j < 4; j++) m[i][j] = i * 10 + j; m[1] = new int[] { 7, 8 }; int[][][] p = new int[2][3][]; p[1][2] = m[2]; long[][] lg = new long[2][2]; lg[1][1] = 5L << 33; Conform.show("array.multi", m.length + "," + m[1].length + "," + m[2][3] + "," + p[1][2][1] + "," + (p[0][0] == null) + "," + lg[1][1] + "," + p.length + p[0].length);
        int[][] jag = { { 1 }, { 2, 3 }, {}, { 4, 5, 6 } }; int js = 0; for (int i = 0; i < jag.length; i++) for (int j = 0; j < jag[i].length; j++) js = js * 10 + jag[i][j]; Conform.show("array.jagged", js);
        int[] a = new int[20]; for (int i = 0; i < 20; i++) a[i] = i; System.arraycopy(a, 0, a, 3, 10); for (int i = 0; i < 20; i++) Conform.put(a[i]); System.arraycopy(a, 5, a, 1, 12); for (int i = 0; i < 20; i++) Conform.put(a[i]); Conform.hash("array.copy");
        Object[] oc = { "a", "b", new Integer(3), "d" }; String[] sc = new String[4]; String r = copy(oc, 0, sc, 0, 2) + copy(oc, 0, sc, 0, 4) + sc[0] + sc[1] + sc[2] + sc[3];
        r += copy(a, 0, b, 0, 1) + copy(a, -1, a, 0, 1) + copy(a, 0, a, 0, 21) + copy(a, 20, a, 20, 0) + copy(a, 0, a, 0, -1) + copy(null, 0, a, 0, 1) + copy(a, 0, null, 0, 1) + copy("x", 0, a, 0, 1) + copy(a, Integer.MAX_VALUE, a, 0, 5) + copy(m, 0, new Object[3], 0, 3) + copy(l, 2, l, 3, 5) + copy(d, 2, d, 1, 5) + copy(new Object[2], 0, new int[2], 0, 1);
        Conform.show("array.copyerr", r); for (int i = 0; i < 10; i++) { Conform.put(l[i]); Conform.put(d[i]); } Conform.hash("array.copy64");
        Conform.show("array.null", tryLen(null) + tryLen(new int[3]) + tryLen(new int[0]));
        Object ia = new int[2]; Object sa = new String[1][2]; Conform.show("array.inst", "" + (ia instanceof int[]) + (ia instanceof Object) + (ia instanceof Object[]) + (sa instanceof Object[]) + (sa instanceof Object[][]) + (sa instanceof String[][]) + (sa instanceof String[]) + (ia instanceof byte[]) + (sa instanceof Runnable[][]) + (sa instanceof Cloneable) + (m instanceof Object[]) + (new Object[0] instanceof Object[]));
        Conform.show("array.cast", cast(ia, 0) + cast(ia, 1) + cast(sa, 1) + cast(sa, 2) + cast(new Thread[1], 3) + cast(new String[1], 3) + cast(null, 2));
        int[] cl = new int[] { 3, 1, 2 }; int[] c2 = (int[]) cl.clone(); c2[0] = 9; Conform.show("array.clone", cl[0] + "," + c2[0] + "," + c2.length);
        byte[] big = new byte[70000]; big[69999] = 5; big[65536] = 3; Conform.show("array.big", big.length + "," + big[69999] + big[65536] + big[4463]);
    }
    static String tryLen(int[] a) { try { return "" + a.length; } catch (NullPointerException e) { return "npe"; } }
    static String cast(Object o, int k) { try { switch (k) { case 0: int[] i = (int[]) o; return "i"; case 1: Object[] x = (Object[]) o; return "o"; case 2: String[][] s = (String[][]) o; return "s"; default: Runnable[] r = (Runnable[]) o; return "r"; } } catch (ClassCastException e) { return "cce"; } }
}
