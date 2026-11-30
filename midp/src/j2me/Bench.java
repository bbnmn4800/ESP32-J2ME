package j2me;

/* JVM micro-benchmark, started from the serial console with "!bench" (tools/console.py --bench).
 * Each test reports thousands of operations per second; "score" is the geometric mean, so a
 * change that speeds everything up by 1.5x raises the score by 1.5x. Results go to the console:
 *   [bench] loop        :   9123 kop/s
 *   [bench] score 1234
 * Keep the tests stable: comparing scores across builds is the point. */
public class Bench {
    interface Shape { int area(int k); }

    static class Base {
        int v = 3;
        int inherited(int x) { return x + v; }          // never overridden: inherited-call path
        int virt(int x) { return x ^ v; }
    }
    static class A extends Base implements Shape {
        int virt(int x) { return x + 1; }
        public int area(int k) { return k + 2; }
    }
    static class B extends Base implements Shape {
        int virt(int x) { return x - 1; }
        public int area(int k) { return k - 2; }
    }
    static final class Small { int a, b; Small(int a) { this.a = a; } }

    static int sfield;
    int ifield;
    static int sink;

    static int stat(int x) { return x + 1; }
    synchronized int sync(int x) { return x + 1; }

    private static long t0;
    private static void start() { t0 = System.currentTimeMillis(); }
    private static double geo = 0, geo16 = 0;
    private static int nTests = 0;

    private static void done(String name, int ops) {
        long ms = System.currentTimeMillis() - t0;
        if (ms <= 0) ms = 1;
        long kops = (long) ops / ms;                     // ops per ms == kops per s
        String n = name;
        while (n.length() < 12) n = n + " ";
        System.out.println("[bench] " + n + ": " + kops + " kop/s  (" + ms + " ms)");
        geo += Math.log((double) (kops > 0 ? kops : 1));
        nTests++;
        if (nTests == 16) geo16 = geo;
        board.Sys.vmstat(name);
    }

    public static void main(String[] args) {
        System.out.println("[bench] start");
        board.Sys.vmstat("startup");
        Bench self = new Bench();
        A a = new A();
        B b = new B();
        Base[] mix = { a, b };
        Shape[] shapes = { a, b };
        int x = 0;

        start();                                          // 1. ALU + branch
        for (int i = 0; i < 1000000; i++) { x += i ^ (x >> 3); if ((i & 7) == 0) x--; }
        sink += x; done("loop", 1000000);

        start();                                          // 2. static call
        for (int i = 0; i < 200000; i++) x = stat(x);
        sink += x; done("static call", 200000);

        start();                                          // 3. virtual, monomorphic, declared in receiver
        for (int i = 0; i < 200000; i++) x = a.virt(x);
        sink += x; done("virtual", 200000);

        start();                                          // 4. virtual, inherited method
        for (int i = 0; i < 200000; i++) x = a.inherited(x);
        sink += x; done("inherited", 200000);

        start();                                          // 5. virtual, two receiver types
        for (int i = 0; i < 200000; i++) x = mix[i & 1].virt(x);
        sink += x; done("polymorphic", 200000);

        start();                                          // 6. interface call
        for (int i = 0; i < 200000; i++) x = shapes[i & 1].area(x);
        sink += x; done("interface", 200000);

        start();                                          // 7. instance + static fields
        for (int i = 0; i < 500000; i++) { self.ifield += i; sfield ^= self.ifield; }
        sink += sfield; done("fields", 500000);

        int[] arr = new int[256];
        start();                                          // 8. int[] read/write
        for (int i = 0; i < 500000; i++) { arr[i & 255] += arr[(i + 1) & 255] + 1; }
        sink += arr[7]; done("int[]", 500000);

        byte[] ba = new byte[256];
        start();                                          // 9. byte[] read/write
        for (int i = 0; i < 500000; i++) { ba[i & 255] = (byte) (ba[(i + 3) & 255] + i); }
        sink += ba[9]; done("byte[]", 500000);

        start();                                          // 10. small object allocation
        Small keep = null;
        for (int i = 0; i < 50000; i++) { Small s = new Small(i); s.b = i; if ((i & 1023) == 0) keep = s; }
        sink += keep.a; done("new object", 50000);

        start();                                          // 11. string building
        int len = 0;
        for (int i = 0; i < 5000; i++) { StringBuffer sb = new StringBuffer(); sb.append("x=").append(i).append(','); len += sb.toString().length(); }
        sink += len; done("strings", 5000);

        start();                                          // 12. synchronized call
        for (int i = 0; i < 100000; i++) x = self.sync(x);
        sink += x; done("synchronized", 100000);

        long lx = 1;
        start();                                          // 13. long arithmetic
        for (int i = 0; i < 200000; i++) { lx = lx * 31 + i; lx ^= lx >>> 7; }
        sink += (int) lx; done("long math", 200000);

        float fx = 1.5f;
        start();                                          // 14. float arithmetic
        for (int i = 0; i < 200000; i++) { fx = fx * 1.0001f + 0.5f; if (fx > 1000f) fx -= 999f; }
        sink += (int) fx; done("float math", 200000);

        int[][] grid = new int[32][32];
        start();                                          // 15. 2D array walk (tile maps)
        for (int r = 0; r < 200; r++)
            for (int i = 0; i < 32; i++) { int[] row = grid[i]; for (int j = 0; j < 32; j++) row[j] += i + j; }
        sink += grid[3][4]; done("2d array", 200 * 32 * 32);

        start();                                          // 16. switch dispatch (state machines)
        int st = 0;
        for (int i = 0; i < 300000; i++) {
            switch (st) {
                case 0: st = 3; break;
                case 1: st = 0; x++; break;
                case 2: st = 1; break;
                case 3: st = 2; break;
                default: st = 0;
            }
        }
        sink += x; done("switch", 300000);

        Object[] objs = { a, b, "s", new int[1] };
        start();                                          // 17. native call
        for (int i = 0; i < 100000; i++) x += System.identityHashCode(objs[i & 3]) & 1;
        sink += x; done("native call", 100000);

        int[] src = new int[16], dst = new int[16];
        start();                                          // 18. System.arraycopy (native, 16 ints)
        for (int i = 0; i < 50000; i++) { src[i & 15] = i; System.arraycopy(src, 0, dst, 0, 16); }
        sink += dst[5]; done("arraycopy", 50000);

        java.util.Vector<Object> vec = new java.util.Vector<>();
        start();                                          // 19. Vector (synchronized) add/get
        for (int i = 0; i < 20000; i++) { if (vec.size() > 64) vec.removeAllElements(); vec.addElement(a); x += vec.elementAt(vec.size() - 1) == a ? 1 : 0; }
        sink += x; done("vector", 20000);

        java.util.Hashtable<Integer, Object> ht = new java.util.Hashtable<>();
        Integer[] keys = new Integer[64];
        for (int i = 0; i < 64; i++) keys[i] = Integer.valueOf(i);
        start();                                          // 20. Hashtable (synchronized) put/get
        for (int i = 0; i < 20000; i++) { ht.put(keys[i & 63], a); if (ht.get(keys[(i * 7) & 63]) != null) x++; }
        sink += x; done("hashtable", 20000);

        start();                                          // 21. instanceof + checkcast
        for (int i = 0; i < 200000; i++) { Object o = mix[i & 1]; if (o instanceof A) x += ((A) o).v; else x -= ((Base) o).v; }
        sink += x; done("typecheck", 200000);

        System.out.println("[bench] score " + (int) Math.exp(geo16 / 16) + "  (first 16 tests, comparable)  extended "
            + (int) Math.exp(geo / nTests) + " (" + nTests + " tests, sink " + (sink & 0xFF) + ")");
        System.out.println("[bench] done");
        while (true) { try { Thread.sleep(1000); } catch (InterruptedException e) {} }
    }
}
