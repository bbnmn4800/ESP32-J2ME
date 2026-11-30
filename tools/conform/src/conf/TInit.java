package conf;

public class TInit implements Conform.Test {
    static StringBuffer log = new StringBuffer();
    static int mark(String s) { log.append(s).append(' '); return 1; }
    static void flush(String n) { Conform.show(n, log.toString().trim()); log.setLength(0); }

    static class S1 { static int a = mark("S1"); static final int CONST = 5; static void touch() { } }
    static class S2 extends S1 { static int b = mark("S2"); static int f() { return 1; } }
    static class S3 extends S2 { static int c = mark("S3"); S3() { mark("S3()"); } { mark("S3inst"); } }
    interface I1 { int X = mark("I1"); void m(); }
    static class Im implements I1 { static int d = mark("Im"); public void m() { mark("m"); } }
    static class Cyc1 { static int a = mark("Cyc1"); static int v = Cyc2.w + 1; static int tail = mark("Cyc1end"); }
    static class Cyc2 { static int a = mark("Cyc2"); static int w = Cyc1.v + 10; }
    static class Bad { static int a = mark("Bad"); static int b = fail(); static int fail() { mark("failing"); throw new IllegalStateException("boom"); } static void use() { } }
    static class P { P() { mark("P()"); hook(); } void hook() { mark("P.hook"); } }
    static class Q extends P { int v = 7; Q() { super(); mark("Q()" + v); } void hook() { mark("Q.hook" + v); } }
    static class OnlyStaticField extends S1 { static int z = mark("OSF"); }
    static class Arr { static int a = mark("Arr"); }
    static class Single { static final Single I = new Single(); static int n = 5; int seen; Single() { seen = n; mark("Single"); } }
    static class Chain1 { static int v = mark("Ch1") + Chain2.v; } static class Chain2 { static int v = mark("Ch2") + Chain3.v; } static class Chain3 { static int v = mark("Ch3"); static { for (int i = 0; i < 3; i++) v += i; } }
    static class NewMe extends S4 { static int x = mark("NewMe"); } static class S4 { static int x = mark("S4"); }
    static class BadNew { static int a = 1 / zero(); } static int zero() { return 0; }

    public void run() {
        mark("" + S1.CONST); flush("init.const");
        Arr[] arr = new Arr[3]; mark("" + (arr instanceof Object[])); flush("init.array");
        new S3(); flush("init.super"); S2.f(); flush("init.again");
        mark("" + OnlyStaticField.CONST); flush("init.const2"); mark("" + OnlyStaticField.z); flush("init.sub");
        I1 i = new Im(); i.m(); flush("init.iface"); mark("" + I1.X); flush("init.iface2");
        mark("" + Cyc1.v); mark("" + Cyc2.w); flush("init.cycle");
        new Q(); flush("init.ctor");
        mark("" + Single.I.seen + Single.n); flush("init.single");
        mark("" + Chain1.v); flush("init.chain");
        new NewMe(); flush("init.new");
        String r = ""; for (int k = 0; k < 2; k++) try { Bad.use(); r += "ok "; } catch (Throwable t) { r += t.getClass().getName() + " "; } log.append(r); flush("init.bad");
        r = ""; for (int k = 0; k < 2; k++) try { new BadNew(); r += "ok "; } catch (Throwable t) { r += t.getClass().getName() + " "; } log.append(r); flush("init.badnew");
    }
}
