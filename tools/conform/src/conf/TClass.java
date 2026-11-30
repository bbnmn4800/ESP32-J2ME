package conf;

public class TClass implements Conform.Test {
    interface I { } interface J extends I { } static class A implements J { } static class B extends A { } static class AB { } static class C extends AB implements Runnable { public void run() { } } static class Deep extends B { } static class Other implements I { }
    static String in(Object o) { return "" + (o instanceof I ? 1 : 0) + (o instanceof J ? 1 : 0) + (o instanceof A ? 1 : 0) + (o instanceof B ? 1 : 0) + (o instanceof AB ? 1 : 0) + (o instanceof C ? 1 : 0) + (o instanceof Runnable ? 1 : 0) + (o instanceof Deep ? 1 : 0) + (o instanceof Object ? 1 : 0); }
    static String cast(Object o, int k) { try { switch (k) { case 0: return "" + (((I) o) == o); case 1: return "" + (((J) o) == o); case 2: return "" + (((A) o) == o); case 3: return "" + (((B) o) == o); case 4: return "" + (((AB) o) == o); case 5: return "" + (((Runnable) o) == o); default: return "" + (((Deep) o) == o); } } catch (ClassCastException e) { return "X"; } }
    static String nm(String n) { try { return Class.forName(n).getName(); } catch (Throwable e) { return e.getClass().getName(); } }
    public void run() throws Throwable {
        Object[] os = { new A(), new B(), new AB(), new C(), new Deep(), new Other(), "s", new int[1], new A[1], null }; String r = ""; for (int k = 0; k < 2; k++) for (int i = 0; i < os.length; i++) r += in(os[i]) + " "; Conform.show("class.inst", r);
        r = ""; for (int k = 0; k < 7; k++) { for (int i = 0; i < os.length; i++) r += cast(os[i], k); r += " "; } Conform.show("class.cast", r);
        Conform.show("class.name", new A().getClass().getName() + "," + "".getClass().getName() + "," + new int[0].getClass().getName() + "," + new String[0][0].getClass().getName() + "," + A.class.getName() + "," + int[][].class.getName() + "," + Object[].class.getName());
        Conform.show("class.forname", nm("java.lang.String") + "," + nm("conf.TClass$B") + "," + nm("[I") + "," + nm("[Ljava.lang.String;") + "," + nm("conf.Nope") + "," + nm("") + "," + nm("conf/TClass"));
        Conform.show("class.ident", "" + ((Object) new A().getClass() == A.class) + ((Object) new B().getClass() == A.class) + ((Object) Class.forName("conf.TClass$A") == A.class) + ((Object) int[].class == new int[5].getClass()) + ((Object) String[].class == new String[0].getClass()) + A.class.equals(B.class) + ((Object) A.class.getClass() == Class.class));
        Conform.show("class.rel", "" + I.class.isAssignableFrom(B.class) + B.class.isAssignableFrom(A.class) + Object.class.isAssignableFrom(int[].class) + I.class.isInstance(new Deep()) + Runnable.class.isInstance("x") + A.class.isInstance(null) + I.class.isInterface() + A.class.isInterface() + int[].class.isArray() + A.class.isArray() + Object[].class.isAssignableFrom(String[].class) + Object[].class.isAssignableFrom(int[].class) + Object[].class.isAssignableFrom(int[][].class));
        Conform.show("class.object", "" + new Object().equals(new Object()) + (os[0].hashCode() == os[0].hashCode()) + (System.identityHashCode(os[0]) == os[0].hashCode())); Conform.show("class.newinst", Class.forName("conf.TClass$C").newInstance().getClass().getName() + in(Class.forName("conf.TClass$Deep").newInstance()));
        Class k = os[1].getClass(); synchronized (k) { Conform.show("class.lock", k.getName()); } Conform.show("class.toString", A.class + "," + I.class + "," + (os[6].toString()));
    }
}
