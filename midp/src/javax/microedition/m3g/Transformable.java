package javax.microedition.m3g;

import board.M3g;

public abstract class Transformable extends Object3D {
    final float[] trs = { 0, 0, 0, 0, 0, 0, 1, 1, 1, 1 };   // translation, orientation (quaternion), scale
    float[] generic;                                        // null = identity
    private final float[] comp = new float[16];
    private boolean dirty = true;

    Transformable() {}

    float[] local() {
        if (dirty) { M3g.compose(comp, trs, generic); dirty = false; }
        return comp;
    }
    void changed() { dirty = true; }

    public void setOrientation(float angle, float ax, float ay, float az) {
        if (angle != 0 && ax == 0 && ay == 0 && az == 0) throw new IllegalArgumentException();
        M3g.quat(trs, 3, angle, ax, ay, az);
        changed();
    }
    public void postRotate(float angle, float ax, float ay, float az) { rotate(angle, ax, ay, az, true); }
    public void preRotate(float angle, float ax, float ay, float az) { rotate(angle, ax, ay, az, false); }
    private void rotate(float angle, float ax, float ay, float az, boolean post) {
        if (angle == 0) return;
        if (ax == 0 && ay == 0 && az == 0) throw new IllegalArgumentException();
        float[] r = new float[4];
        M3g.quat(r, 0, angle, ax, ay, az);
        float[] t = trs;
        if (post) qmul(t, t[3], t[4], t[5], t[6], r[0], r[1], r[2], r[3]);
        else qmul(t, r[0], r[1], r[2], r[3], t[3], t[4], t[5], t[6]);
        changed();
    }
    private static void qmul(float[] o, float ax, float ay, float az, float aw, float bx, float by, float bz, float bw) {
        o[3] = aw * bx + ax * bw + ay * bz - az * by;
        o[4] = aw * by - ax * bz + ay * bw + az * bx;
        o[5] = aw * bz + ax * by - ay * bx + az * bw;
        o[6] = aw * bw - ax * bx - ay * by - az * bz;
    }
    public void getOrientation(float[] a) {
        if (a.length < 4) throw new IllegalArgumentException();
        M3g.axis(trs, 3, a);
    }
    public void setScale(float sx, float sy, float sz) { trs[7] = sx; trs[8] = sy; trs[9] = sz; changed(); }
    public void scale(float sx, float sy, float sz) { trs[7] *= sx; trs[8] *= sy; trs[9] *= sz; changed(); }
    public void getScale(float[] v) {
        if (v.length < 3) throw new IllegalArgumentException();
        System.arraycopy(trs, 7, v, 0, 3);
    }
    public void setTranslation(float tx, float ty, float tz) { trs[0] = tx; trs[1] = ty; trs[2] = tz; changed(); }
    public void translate(float tx, float ty, float tz) { trs[0] += tx; trs[1] += ty; trs[2] += tz; changed(); }
    public void getTranslation(float[] v) {
        if (v.length < 3) throw new IllegalArgumentException();
        System.arraycopy(trs, 0, v, 0, 3);
    }
    public void setTransform(Transform t) {
        if (t == null) generic = null;
        else {
            if (this instanceof Node && (t.m[12] != 0 || t.m[13] != 0 || t.m[14] != 0 || t.m[15] != 1))
                throw new IllegalArgumentException("bottom row");
            if (generic == null) generic = new float[16];
            System.arraycopy(t.m, 0, generic, 0, 16);
        }
        changed();
    }
    public void getTransform(Transform t) {
        if (generic == null) t.setIdentity();
        else System.arraycopy(generic, 0, t.m, 0, 16);
    }
    public void getCompositeTransform(Transform t) { System.arraycopy(local(), 0, t.m, 0, 16); }

    boolean animates(int p) { return p == AnimationTrack.ORIENTATION || p == AnimationTrack.SCALE || p == AnimationTrack.TRANSLATION; }
    void set(int p, float[] v, int n) {
        switch (p) {
            case AnimationTrack.TRANSLATION: trs[0] = v[0]; trs[1] = v[1]; trs[2] = v[2]; break;
            case AnimationTrack.SCALE: trs[7] = v[0]; trs[8] = n == 1 ? v[0] : v[1]; trs[9] = n == 1 ? v[0] : v[2]; break;
            case AnimationTrack.ORIENTATION: {
                float d = v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3];
                if (d == 0) { trs[3] = trs[4] = trs[5] = 0; trs[6] = 1; }
                else {
                    float k = 1 / (float) Math.sqrt(d);
                    trs[3] = v[0] * k; trs[4] = v[1] * k; trs[5] = v[2] * k; trs[6] = v[3] * k;
                }
                break;
            }
        }
        changed();
    }
    void base(Object3D o) { super.base(o); trsOf((Transformable) o); }
    void baseOfTransformable(Transformable o) { baseOf3D(o); trsOf(o); }
    private void trsOf(Transformable t) {
        System.arraycopy(trs, 0, t.trs, 0, 10);
        if (generic != null) { t.generic = new float[16]; System.arraycopy(generic, 0, t.generic, 0, 16); }
        t.changed();
    }
}
