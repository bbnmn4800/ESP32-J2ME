package conf;

public class TCall implements Conform.Test {
    static abstract class Sh { int id; Sh(int i) { id = i; } abstract int area(); int twice() { return area() * 2; } private int priv() { return 1; } int callPriv() { return priv(); } static int st(int a) { return a + 1; } public String toString() { return "Sh" + id; } synchronized int sy(int k) { return k + id; } }
    static class Sq extends Sh { int s; Sq(int s) { super(s); this.s = s; } int area() { return s * s; } private int priv() { return 2; } int callPriv2() { return priv() + super.callPriv(); } static int st(int a) { return a + 2; } int twice() { return super.twice() + 1; } synchronized int sy(int k) { return super.sy(k) * 2; } }
    static class Cu extends Sq { Cu(int s) { super(s); } int area() { return super.area() * s; } int twice() { return super.twice() + 100; } public String toString() { return "Cu" + super.toString(); } synchronized int sy(int k) { return k <= 0 ? super.sy(k) : sy(k - 1) + super.sy(k); } }
    interface If1 { int go(int a); } interface If2 extends If1 { int go2(long a, int b, double c); } interface If3 { int go(int a); int sz(); }
    static abstract class Abs implements If2, If3 { int viaAbs(int k) { return go(k) + sz(); } }
    static class Con extends Abs { public int go(int a) { return a * 3; } public int go2(long a, int b, double c) { return (int) (a + b + c); } public int sz() { return 1000; } }
    static class Con2 implements If3, If1 { public int go(int a) { return -a; } public int sz() { return 5; } }
    static class Par { public int go(int a) { return a + 7; } public int sz() { return 3; } } static class Inh extends Par implements If1, If3 { }
    static class Ov { String m(Object o) { return "O"; } String m(String s) { return "S"; } String m(int i) { return "I"; } String m(long l) { return "L"; } String m(double d) { return "D"; } String m(char c) { return "C"; } String m(Object[] a) { return "A"; } String m(byte b) { return "B"; } }
    static long args(byte a, short b, char c, int d, long e, float f, double g, boolean h, Object i, int[] j, long k, double l, int m) { return a + b + c + d + e + (long) f + (long) g + (h ? 1 : 0) + i.hashCode() + j[0] + k + (long) l + m; }
    static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
    static int ack(int m, int n) { return m == 0 ? n + 1 : n == 0 ? ack(m - 1, 1) : ack(m - 1, ack(m, n - 1)); }
    static boolean even(int n) { return n == 0 || odd(n - 1); } static boolean odd(int n) { return n != 0 && even(n - 1); }
    static int depth; static void rec() { depth++; rec(); }
    static int deep(int n, long a, double b) { return n == 0 ? (int) (a + b) : deep(n - 1, a + n, b * 0.5) + 1; }
    int inst(int a, long b, int c) { return a + (int) b + c + fld; } int fld = 4;
    static String vs(Object o) { return o.toString() + o.equals(o) + o.hashCode(); }
    static Object ret(int k) { switch (k) { case 0: return null; case 1: return "s"; case 2: return new int[2]; default: return new Integer(k); } }
    static synchronized int ssync(int k) { return k == 0 ? 1 : ssync(k - 1) + 1; }
    interface Def { int base(); default int plus(int k) { return base() + k; } static int stat(int k) { return k * 5; } }
    static class DefImp implements Def { public int base() { return 10; } } static class DefOver implements Def { public int base() { return 20; } public int plus(int k) { return Def.super.plus(k) * 2; } }

    public void run() {
        Sh[] sh = { new Sq(3), new Cu(4), new Sq(5), new Cu(2) }; String r = ""; for (int k = 0; k < 3; k++) for (int i = 0; i < sh.length; i++) r += sh[i].area() + "/" + sh[i].twice() + "/" + sh[i].callPriv() + "/" + ((Sq) sh[i]).callPriv2() + sh[i] + " "; Conform.show("call.virtual", r);
        r = ""; for (int i = 0; i < sh.length; i++) for (int k = 0; k < 3; k++) r += sh[i].sy(k) + ","; Conform.show("call.supersync", r);
        Conform.show("call.static", Sh.st(1) + "," + Sq.st(1) + "," + Cu.st(1) + "," + ssync(5));
        If1[] fs = { new Con(), new Con2(), new Inh(), new Con() }; int t = 0; for (int k = 0; k < 4; k++) for (int i = 0; i < fs.length; i++) t = t * 5 + fs[i].go(i + k); Conform.show("call.iface", t);
        If3[] f3 = { new Con(), new Con2(), new Inh() }; t = 0; for (int i = 0; i < 3; i++) t = t * 10 + f3[i].sz() + f3[i].go(2); Conform.show("call.iface3", t + "," + ((If2) f3[0]).go2(1L << 33, 4, 5.9) + "," + ((Abs) f3[0]).viaAbs(6));
        Ov o = new Ov(); Conform.show("call.overload", o.m("x") + o.m((Object) "x") + o.m(1) + o.m(1L) + o.m(1f) + o.m('c') + o.m(new String[0]) + o.m((byte) 1) + o.m((short) 1) + o.m(null == null ? (Object) null : ""));
        Conform.show("call.args", args((byte) -1, (short) 300, 'x', 70000, 1L << 40, 1.5f, 2.5e10, true, new Integer(5), new int[] { 9 }, -3L, 1e3, 77));
        Conform.show("call.rec", fib(18) + "," + ack(2, 6) + "," + even(60) + odd(61) + "," + deep(100, 5L, 1024.0));
        String so; try { rec(); so = "no"; } catch (StackOverflowError e) { so = "SOE"; } Conform.show("call.overflow", so + (depth > 100)); depth = 0; try { rec(); so = "no"; } catch (StackOverflowError e) { so = "SOE"; } Conform.show("call.overflow2", so + (depth > 100) + fib(10));
        Conform.show("call.inst", new TCall().inst(1, 1L << 32 | 2, 3)); Conform.show("call.object", vs("str") + vs(new Integer(7)));
        r = ""; for (int i = 0; i < 4; i++) { Object q = ret(i); r += (q == null ? "null" : q.getClass().getName()) + ","; } Conform.show("call.ret", r);
        r = ""; Sh n = null; try { n.area(); } catch (NullPointerException e) { r += "N"; } If1 ni = null; try { ni.go(1); } catch (NullPointerException e) { r += "N"; } try { n.sy(1); } catch (NullPointerException e) { r += "N"; } Sq nq = null; try { nq.callPriv2(); } catch (NullPointerException e) { r += "N"; } for (int i = 0; i < 3; i++) { Sh x = i == 1 ? null : sh[i]; try { r += x.area(); } catch (NullPointerException e) { r += "N"; } } String ns = null; try { ns.length(); } catch (NullPointerException e) { r += "N"; } Conform.show("call.npe", r);
        Def[] df = { new DefImp(), new DefOver() }; Conform.show("call.default", df[0].plus(1) + "," + df[1].plus(1) + "," + Def.stat(3));
        Object self = new Object() { int k = 5; public String toString() { return "anon" + k + fld; } }; Conform.show("call.anon", self.toString());
        final int cap = 12; If1 cl = new If1() { public int go(int a) { return a + cap + fld; } }; class Loc implements If1 { int b; Loc(int b) { this.b = b; } public int go(int a) { return a * b + cap; } } Conform.show("call.closure", cl.go(1) + "," + new Loc(3).go(2));
    }
}
