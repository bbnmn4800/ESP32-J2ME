package javax.microedition.m3g;

import board.M3g;

public class Camera extends Node {
    public static final int GENERIC = 48, PARALLEL = 49, PERSPECTIVE = 50;
    private int type = GENERIC;
    private final float[] p = new float[4];
    private final float[] m = new float[16];
    private boolean dirty;

    public Camera() { Transform.identity(m); }

    public void setParallel(float height, float aspect, float near, float far) {
        if (height <= 0 || aspect <= 0) throw new IllegalArgumentException();
        set(PARALLEL, height, aspect, near, far);
    }
    public void setPerspective(float fovy, float aspect, float near, float far) {
        if (fovy <= 0 || fovy >= 180 || aspect <= 0 || near <= 0 || far <= 0) throw new IllegalArgumentException();
        set(PERSPECTIVE, fovy, aspect, near, far);
    }
    void set(int t, float a, float b, float c, float d) {
        type = t; p[0] = a; p[1] = b; p[2] = c; p[3] = d;
        dirty = true;
    }
    public void setGeneric(Transform t) {
        System.arraycopy(t.m, 0, m, 0, 16);
        type = GENERIC;
        dirty = false;
    }
    float[] projection() {
        if (dirty) { M3g.projection(m, type == PERSPECTIVE, p); dirty = false; }
        return m;
    }
    void projection(float[] o) { System.arraycopy(projection(), 0, o, 0, 16); }
    public int getProjection(Transform t) {
        if (t != null) {
            if (type != GENERIC && p[2] == p[3]) throw new ArithmeticException();
            System.arraycopy(projection(), 0, t.m, 0, 16);
        }
        return type;
    }
    public int getProjection(float[] v) {
        if (v != null) {
            if (v.length < 4) throw new IllegalArgumentException();
            if (type != GENERIC) System.arraycopy(p, 0, v, 0, 4);
        }
        return type;
    }
    boolean animates(int q) { return q == AnimationTrack.FAR_DISTANCE || q == AnimationTrack.NEAR_DISTANCE || q == AnimationTrack.FIELD_OF_VIEW || super.animates(q); }
    void set(int q, float[] v, int n) {
        switch (q) {
            case AnimationTrack.FIELD_OF_VIEW: p[0] = v[0]; break;
            case AnimationTrack.NEAR_DISTANCE: p[2] = v[0]; break;
            case AnimationTrack.FAR_DISTANCE: p[3] = v[0]; break;
            default: super.set(q, v, n); return;
        }
        if (type != GENERIC) dirty = true;
    }
    Object3D copy() { Camera c = new Camera(); base(c); return c; }
    void base(Object3D o) {
        super.base(o);
        Camera c = (Camera) o;
        c.type = type; c.dirty = dirty;
        System.arraycopy(p, 0, c.p, 0, 4);
        System.arraycopy(m, 0, c.m, 0, 16);
    }
}
