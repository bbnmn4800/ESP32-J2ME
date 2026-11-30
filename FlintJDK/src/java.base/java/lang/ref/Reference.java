package java.lang.ref;

public abstract class Reference<T> {
    /* Object address. An int on purpose: the collector must not trace it. It clears the field when
     * the referent is collected (see Flint::gc). Must stay the first field. */
    private volatile int referent;

    Reference(T referent) {
        set0(referent);
    }

    private native void set0(Object obj);

    private native Object get0();

    @SuppressWarnings("unchecked")
    public T get() {
        return (T)get0();
    }

    public void clear() {
        set0(null);
    }
}
