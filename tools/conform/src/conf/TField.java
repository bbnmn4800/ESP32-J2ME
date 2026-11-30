package conf;

public class TField implements Conform.Test {
    interface Konst { int K = 41; Object OBJ = new Integer(77); int COMPUTED = Integer.parseInt("12"); }
    interface Konst2 extends Konst { String S2 = new String("k2"); }
    static class A { int x = 1; long y = 2; String s = "A"; static int st = 10; static long sl = 11; protected static Object so = "so"; static final int[] TAB = { 1, 2, 3 }; int getX() { return x; } }
    static class B extends A implements Konst2 { int x = 3; String s = "B"; static int own = 20; int getBX() { return x; } int getSuperX() { return super.x; } int sum() { return x + super.x + st + own + K + COMPUTED; } }
    static class C extends B { byte x = -5; int z = 9; long y = 100; int all() { return x + ((B) this).x + ((A) this).x + z + (int) y + (int) ((A) this).y; } }
    static class P { private int v = 5; private static int sv = 6; class In { int get() { return v + sv; } void set(int k) { v = k; sv = k + 1; } } static class Sn { int peek(P p) { return p.v * 10; } } }
    static class Wide { long a = 1, b = 2; double c = 3; int d = 4; long e = 5; float f = 6; byte g = 7; double h = 8; Object o = "o"; long i = 9; char j = 'j'; short k = -10; boolean l = true; }
    static Wide nul() { return null; }

    public void run() {
        C c = new C(); B b = c; A a = c;
        Conform.show("field.hide", a.x + "," + b.x + "," + c.x + "," + a.getX() + "," + b.getBX() + "," + b.getSuperX() + "," + c.all() + "," + a.s + b.s + ((A) b).s + "," + a.y + "," + c.y);
        a.x = 100; b.x = 200; c.x = 50; c.y = 1L << 40; a.y = -1; Conform.show("field.hide2", a.x + "," + b.x + "," + c.x + "," + c.all() + "," + c.y + "," + a.y + "," + b.sum());
        Conform.show("field.static", A.st + "," + B.st + "," + C.st + "," + C.own + "," + C.sl + "," + B.so + "," + C.TAB[1]);
        C.st = 5; B.sl = 1L << 35; C.so = "new"; B.st += 2; C.sl++; Conform.show("field.static2", A.st + "," + A.sl + "," + A.so + "," + B.st + "," + C.sl);
        Conform.show("field.iface", B.K + "," + C.OBJ + "," + B.COMPUTED + "," + C.S2 + "," + ((Integer) B.OBJ).intValue());
        P p = new P(); P.In in = p.new In(); int g = in.get(); in.set(50); Conform.show("field.inner", g + "," + in.get() + "," + new P.Sn().peek(p) + "," + p.v + "," + P.sv);
        Wide w = new Wide(); w.a += w.b; w.c *= w.h; w.d -= w.g; w.e = w.i = w.a + 1; w.f /= 4; w.g += 125; w.j++; w.k *= 4000; w.l = !w.l; Conform.put(w.a); Conform.put(w.b); Conform.put(w.c); Conform.put(w.d); Conform.put(w.e); Conform.put(w.f); Conform.put(w.g); Conform.put(w.h); Conform.put((String) w.o); Conform.put(w.i); Conform.put((int) w.j); Conform.put(w.k); Conform.put(w.l); Conform.hash("field.wide");
        String r = ""; try { r += nul().d; } catch (NullPointerException e) { r += "npe"; } try { nul().a = 5; r += "?"; } catch (NullPointerException e) { r += "npe"; } try { nul().o = "x"; r += "?"; } catch (NullPointerException e) { r += "npe"; } try { r += nul().c; } catch (NullPointerException e) { r += "npe"; } try { r += nul().o; } catch (NullPointerException e) { r += "npe"; } try { nul().j = 'x'; r += "?"; } catch (NullPointerException e) { r += "npe"; }
        for (int i = 0; i < 3; i++) { Wide x = i == 1 ? null : new Wide(); try { r += x.d; x.d = i; r += x.d; x.a = i; r += x.a; x.g = (byte) i; r += x.g; } catch (NullPointerException e) { r += "N"; } }
        Conform.show("field.npe", r);
        Wide[] ws = new Wide[50]; for (int i = 0; i < 50; i++) { ws[i] = new Wide(); ws[i].d = i; ws[i].a = i * 1000000000L; ws[i].o = ws[i / 2]; } long t = 0; for (int i = 0; i < 50; i++) t = t * 7 + ws[i].d + ws[i].a + ((Wide) ws[i].o).d; Conform.show("field.many", t);
    }
}
