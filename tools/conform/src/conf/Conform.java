package conf;

/* JVM conformance suite. The same classes run on the PC's JDK (the reference) and on the board;
 * tools/conform/run.py compares the two logs line by line. Rules: deterministic output only, no
 * APIs outside what the player's class library has, every result printed as "[conf] name value". */
public class Conform {
    static int group;                         /* order of the groups = order of the output */

    public interface Test { void run() throws Throwable; }

    static final StringBuffer acc = new StringBuffer();
    static int h;

    static void put(int v) { h = h * 31 + v; }
    static void put(long v) { put((int) v); put((int) (v >>> 32)); }
    static void put(boolean v) { put(v ? 1 : 0); }
    static void put(float v) { put(Float.floatToIntBits(v)); }
    static void put(double v) { put(Double.doubleToLongBits(v)); }
    static void put(String v) { if (v == null) put(-77); else { put(v.length()); for (int i = 0; i < v.length(); i++) put((int) v.charAt(i)); } }

    static void show(String name, int v) { System.out.println("[conf] " + name + " " + v); }
    static void show(String name, long v) { System.out.println("[conf] " + name + " " + v); }
    static void show(String name, String v) { System.out.println("[conf] " + name + " " + v); }
    static void hash(String name) { show(name, Integer.toHexString(h)); h = 0; }

    static String ex(Throwable t) { return t == null ? "none" : t.getClass().getName(); }

    static void group(String name, Test t) {
        h = 0;
        try { t.run(); }
        catch (Throwable e) { show(name + ".THREW", ex(e) + " " + e.getMessage()); e.printStackTrace(); }
        show(name + ".done", 1);
    }

    static final String[] GROUPS = {
        "TInt", "TDiv", "TLoop", "TLong", "TFloat", "TConv", "TArray", "TField", "TInit", "TCall", "TExcept", "TSwitch",
        "TStack", "TString", "TClass", "TOld", "TSync", "TThread", "TLib", "TGc", "TFix"
    };

    public static void main(String[] args) { run(0, GROUPS.length); }

    static void run(int from, int to) {
        System.out.println("[conf] start");
        for (int i = from; i < to; i++) {
            final String n = GROUPS[i];
            System.out.println("[conf] group " + n);
            try {
                Test t = (Test) Class.forName("conf." + n).newInstance();
                group(n, t);
            } catch (Throwable e) {
                show(n + ".LOAD", ex(e) + ": " + e.getMessage());
            }
        }
        System.out.println("[conf] end");
        try { Thread.sleep(500); } catch (InterruptedException e) { }
    }
}

/* The suite in slices (tools/conform/run.py --parts): with every method compiled it would not fit the JIT's code buffer. */
class Part0 { public static void main(String[] a) { Conform.run(0, 5); } }
class Part1 { public static void main(String[] a) { Conform.run(5, 8); } }
class Part2 { public static void main(String[] a) { Conform.run(8, 10); } }
class Part3 { public static void main(String[] a) { Conform.run(10, 13); } }
class Part4 { public static void main(String[] a) { Conform.run(13, 15); } }
class Part5 { public static void main(String[] a) { Conform.run(15, 17); } }
class Part6 { public static void main(String[] a) { Conform.run(17, 19); } }
class Part7 { public static void main(String[] a) { Conform.run(19, 21); } }
