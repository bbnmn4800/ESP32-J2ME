package conf;

/* dup / dup_x1 / dup_x2 / dup2 / dup2_x1 / dup2_x2 in every combination javac produces, wide locals, ldc_w. */
public class TStack implements Conform.Test {
    int i; long l; double d; static int si; static long sl; Integer o; int[] ia = new int[4]; long[] la = new long[4]; double[] da = new double[4]; byte[] ba = new byte[4]; Object[] oa = new Object[4]; TStack next;
    TStack nx() { si++; return this; } int ix() { return si++ & 3; }

    static int wide(int p) {
        int a0=1,a1=2,a2=3,a3=4,a4=5,a5=6,a6=7,a7=8,a8=9,a9=10; long b0=1,b1=2,b2=3,b3=4,b4=5,b5=6,b6=7,b7=8,b8=9,b9=10,b10=1,b11=2,b12=3,b13=4,b14=5,b15=6,b16=7,b17=8,b18=9,b19=10,b20=1,b21=2,b22=3,b23=4,b24=5,b25=6,b26=7,b27=8,b28=9,b29=10,
        c0=1,c1=2,c2=3,c3=4,c4=5,c5=6,c6=7,c7=8,c8=9,c9=10,c10=1,c11=2,c12=3,c13=4,c14=5,c15=6,c16=7,c17=8,c18=9,c19=10,c20=1,c21=2,c22=3,c23=4,c24=5,c25=6,c26=7,c27=8,c28=9,c29=10,
        e0=1,e1=2,e2=3,e3=4,e4=5,e5=6,e6=7,e7=8,e8=9,e9=10,e10=1,e11=2,e12=3,e13=4,e14=5,e15=6,e16=7,e17=8,e18=9,e19=10,e20=1,e21=2,e22=3,e23=4,e24=5,e25=6,e26=7,e27=8,e28=9,e29=10,
        g0=1,g1=2,g2=3,g3=4,g4=5,g5=6,g6=7,g7=8,g8=9,g9=10,g10=1,g11=2,g12=3,g13=4,g14=5,g15=6,g16=7,g17=8,g18=9,g19=10,g20=1,g21=2,g22=3,g23=4,g24=5,g25=6,g26=7,g27=8,g28=9,g29=10;
        int w0 = p, w1 = p + 1; long w2 = p * 3L; float w3 = p / 2f; double w4 = p / 4.0; String w5 = "w" + p; int[] w6 = { p, 2, 3 };
        w0 += 1000; w0++; w1 -= 40000; w2 += w0; w3 *= 2; w4 -= w1; w6[1] += w0; w5 += w6.length; for (int k = 0; k < 10; k++) { w0 += k; w1 ^= w0; w2 = w2 * 3 + w1; w6[k % 3]++; }
        a0 += (int) (b29 + c29 + e29 + g29); return a0 + w0 + w1 + (int) w2 + (int) w3 + (int) w4 + w5.length() + w6[0] + w6[1] + w6[2];
    }

    public void run() {
        TStack s = this; s.next = s; int x, y; long p, q; double u, v; Object a, b;
        x = y = s.i = 5; Conform.put(x + y + s.i); x = s.i++; Conform.put(x); x = ++s.i; Conform.put(x); x = s.i += 7; Conform.put(x); x = s.nx().i -= 2; Conform.put(x); y = s.nx().i++ + s.nx().i--; Conform.put(y); Conform.put(si); Conform.hash("stack.intfield");
        p = q = s.l = 1L << 40; Conform.put(p + q + s.l); p = s.l++; Conform.put(p); p = ++s.l; Conform.put(p); p = s.nx().l += 7; Conform.put(p); q = s.nx().l-- - --s.nx().l; Conform.put(q); p = sl = 6; p += sl++; p -= ++sl; Conform.put(p); Conform.hash("stack.longfield");
        u = v = s.d = 1.5; Conform.put(u + v + s.d); u = s.d++; Conform.put(u); u = --s.d; Conform.put(u); u = s.nx().d *= 3; Conform.put(u); Conform.hash("stack.dblfield");
        si = 0; x = y = ia[ix()] = 9; Conform.put(x + y); x = ia[ix()]++; Conform.put(x); x = --ia[ix()]; Conform.put(x); x = ia[ix()] += 5; Conform.put(x); x = ia[ia[0] & 1] = ia[1] = 4; for (int k = 0; k < 4; k++) Conform.put(ia[k]); Conform.put(x); Conform.hash("stack.intarr");
        si = 0; p = q = la[ix()] = 1L << 34; Conform.put(p + q); p = la[ix()]++; Conform.put(p); p = --la[ix()]; Conform.put(p); p = la[ix()] += 5; Conform.put(p); for (int k = 0; k < 4; k++) Conform.put(la[k]); Conform.hash("stack.longarr");
        si = 0; u = v = da[ix()] = 2.25; Conform.put(u + v); u = da[ix()]++; Conform.put(u); u = --da[ix()]; Conform.put(u); u = da[ix()] -= 5; Conform.put(u); for (int k = 0; k < 4; k++) Conform.put(da[k]); Conform.hash("stack.dblarr");
        si = 0; x = ba[ix()] += 200; Conform.put(x); x = ba[ix()]--; Conform.put(x); x = ++ba[ix()]; Conform.put(x); byte bb = ba[ix()] = ba[0] = 77; Conform.put(bb); for (int k = 0; k < 4; k++) Conform.put(ba[k]); Conform.hash("stack.bytearr");
        a = b = oa[1] = oa[2] = "q"; Conform.put("" + a + b + oa[0] + oa[1] + oa[2]); s.o = new Integer(4); s.next.next.next.o = new Integer(s.next.o.intValue() + 1); Conform.put(s.o.intValue()); Conform.hash("stack.obj");
        si = 3; x = si++ + ++si * si--; Conform.put(x); x = si = si + si++; Conform.put(x); Conform.put(si); sl = 5; p = sl++ * sl-- + (sl += 2); Conform.put(p); Conform.put(sl); Conform.hash("stack.static");
        Conform.show("stack.wide", wide(10) + "," + wide(-5)); Conform.show("stack.ldcw", TConst.sum()); String str = "x"; str += 1 + 2; str += "y" + 1 + 2L + 'c' + 1.5f + true + null; Conform.show("stack.concat", str);
        "discard".length(); Math.abs(5L); ix(); new Object(); nx().nx(); Conform.show("stack.pop", si);
    }
}
