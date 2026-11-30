package conf;

public class TExcept implements Conform.Test {
    static class E1 extends Exception { int code; E1(int c) { super("e1-" + c); code = c; } } static class E2 extends E1 { E2(int c) { super(c * 10); } } static class R1 extends RuntimeException { R1(String s) { super(s); } }
    static StringBuffer log = new StringBuffer();
    static void l(String s) { log.append(s); }
    static void thr(int k) throws E1 { switch (k) { case 1: throw new E1(1); case 2: throw new E2(2); case 3: throw new R1("r"); case 4: throw new Error("err"); case 5: Object o = "s"; Integer i = (Integer) o; break; case 6: int[] a = null; a[0] = 1; break; case 7: throw null; default: l("ok"); } }
    static int fin(int k) { try { l("t"); if (k == 1) return 1; if (k == 2) throw new R1("x"); l("n"); } catch (R1 e) { l("c"); return 2; } finally { l("f"); if (k == 3) return 3; } return 4; }
    static int nest(int k) { int r = 0; try { try { thr(k); r += 1; } catch (E2 e) { r += 10 + e.code; throw new R1("n" + e.code); } catch (E1 e) { r += 100 + e.code; } finally { r += 1000; } r += 5; } catch (R1 e) { r += 10000 + e.getMessage().length(); } catch (Throwable t) { r += 100000; } finally { r *= 2; } return r; }
    static int loopFin() { int n = 0; for (int i = 0; i < 10; i++) { try { if (i == 3) continue; if (i == 7) break; n += i; } finally { n += 100; } } return n; }
    static int finOver() { int x = 1; try { return x; } finally { x = 50; } }
    static int deepThrow(int n) throws E1 { if (n == 0) throw new E1(42); try { return deepThrow(n - 1); } finally { log.append(n % 10); } }
    static int rethrow() { try { try { thr(1); } catch (E1 e) { l("a"); throw e; } } catch (E1 e) { l("b" + e.code); return e.code; } return 0; }
    static int inCatch() throws E1 { try { try { thr(3); } catch (R1 e) { l("1"); int[] a = new int[1]; a[5] = 2; } finally { l("2"); } } catch (IndexOutOfBoundsException e) { l("3"); } return 1; }
    static void finThrows() { try { try { throw new R1("first"); } finally { Object o = null; o.hashCode(); } } catch (NullPointerException e) { l("npe"); } catch (R1 e) { l("r1"); } }
    static synchronized void syncThrow(int k) { if (k == 0) throw new R1("sync"); syncThrow(k - 1); }
    synchronized void isyncThrow() throws E1 { synchronized (log) { throw new E1(9); } }
    public static class CtorThrows { public CtorThrows() { throw new R1("ctor"); } } public static class CtorOk { public int v; public CtorOk() { try { throw new R1("in"); } catch (R1 e) { v = 5; } } }
    static abstract class Abst { } interface Ifc { }
    static String cls(String n) { try { Object o = Class.forName(n).newInstance(); return o.getClass().getName(); } catch (Throwable t) { return t.getClass().getName(); } }
    static String afterNative() { int a = 3; long b = 4; String s = "k"; try { Class.forName("conf.TExcept$CtorThrows").newInstance(); } catch (R1 e) { s += a + b + e.getMessage(); } catch (Throwable t) { s += "?" + t.getClass().getName(); } return s + a + b; }
    static int many() { int n = 0; for (int i = 0; i < 2000; i++) { try { thr(i % 8); n++; } catch (E1 e) { n += e.code; } catch (RuntimeException e) { n += 3; } catch (Error e) { n += 5; } } return n; }
    static String mc(int k) { try { thr(k); return "none"; } catch (NullPointerException | ClassCastException e) { return "multi:" + e.getClass().getName(); } catch (E1 | R1 | Error e) { return "other:" + e.getClass().getName(); } }
    static int opStack(int a) { return a * 100 + (a > 0 ? tryVal(a) : 5) + Math.abs(tryVal(-a)); }
    static int tryVal(int a) { try { if (a < 0) throw new R1("neg"); return a; } catch (R1 e) { return -1; } }

    public void run() {
        String r = ""; for (int k = 0; k < 8; k++) try { thr(k); r += "ok,"; } catch (E2 e) { r += "E2:" + e.code + e.getMessage() + ","; } catch (E1 e) { r += "E1:" + e.code + e.getMessage() + ","; } catch (R1 e) { r += "R1" + e.getMessage() + ","; } catch (Error e) { r += "Err" + e.getMessage() + ","; } catch (ClassCastException e) { r += "cce,"; } catch (NullPointerException e) { r += "npe,"; } Conform.show("exc.kinds", r);
        log.setLength(0); r = ""; for (int k = 0; k < 4; k++) r += fin(k); Conform.show("exc.finally", r + log);
        r = ""; for (int k = 0; k < 8; k++) r += nest(k) + ","; Conform.show("exc.nest", r); Conform.show("exc.loop", loopFin() + "," + finOver());
        log.setLength(0); try { deepThrow(25); } catch (E1 e) { l("!" + e.code); } Conform.show("exc.deep", log.toString());
        log.setLength(0); rethrow(); try { inCatch(); } catch (E1 e) { l("?"); } finThrows(); Conform.show("exc.flow", log.toString());
        r = ""; for (int k = 0; k < 4; k++) try { syncThrow(k); } catch (R1 e) { r += e.getMessage(); } Conform.show("exc.sync", r); final int[] got = new int[1]; Thread t = new Thread(new Runnable() { public void run() { try { syncThrow(1); } catch (R1 e) { got[0] = 7; } } }); t.start(); try { t.join(5000); } catch (InterruptedException e) { } Conform.show("exc.syncfree", got[0]);
        final TExcept me = this; try { isyncThrow(); } catch (E1 e) { } got[0] = 0; t = new Thread(new Runnable() { public void run() { synchronized (me) { synchronized (log) { got[0] = 8; } } } }); t.start(); try { t.join(5000); } catch (InterruptedException e) { } Conform.show("exc.syncfree2", got[0]);
        Conform.show("exc.newinst", cls("conf.TExcept$CtorOk") + "," + cls("conf.TExcept$CtorThrows") + "," + cls("conf.Missing") + "," + cls("conf.TExcept$Abst") + "," + cls("conf.TExcept$Ifc") + "," + cls("java.lang.StringBuffer"));
        Conform.show("exc.native", afterNative()); Conform.show("exc.many", many()); r = ""; for (int k = 0; k < 8; k++) r += mc(k) + ";"; Conform.show("exc.multi", r); Conform.show("exc.opstack", opStack(3) + "," + opStack(0));
        Throwable c = new RuntimeException("outer", new E1(5)); Conform.show("exc.cause", c.getMessage() + c.getCause().getMessage() + new E1(1) + new Throwable().getMessage() + new Error("z"));
        r = ""; try { r += 5 / (r.length()); } catch (ArithmeticException e) { r += "ae"; } try { r += 5L % (r.length() - 2); } catch (ArithmeticException e) { r += "ae"; } try { r += "abc".charAt(5); } catch (StringIndexOutOfBoundsException e) { r += "sio"; } try { r += Integer.parseInt("12x"); } catch (NumberFormatException e) { r += "nfe"; } try { Object[] oa = new Integer[1]; oa[0] = "s"; } catch (ArrayStoreException e) { r += "ase"; } Conform.show("exc.runtime", r);
    }
}
