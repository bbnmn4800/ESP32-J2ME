package javax.microedition.m3g;

import board.M3g;

public class Transform {
    final float[] m = new float[16];            // row-major

    public Transform() { setIdentity(); }
    public Transform(Transform t) { set(t); }

    public void setIdentity() { identity(m); }
    static void identity(float[] m) {
        for (int i = 0; i < 16; i++) m[i] = 0;
        m[0] = m[5] = m[10] = m[15] = 1;
    }
    public void set(Transform t) { System.arraycopy(t.m, 0, m, 0, 16); }
    public void set(float[] v) {
        if (v.length < 16) throw new IllegalArgumentException();
        System.arraycopy(v, 0, m, 0, 16);
    }
    public void get(float[] v) {
        if (v.length < 16) throw new IllegalArgumentException();
        System.arraycopy(m, 0, v, 0, 16);
    }
    public void invert() { if (!M3g.invert(m, m)) throw new ArithmeticException("singular"); }
    public void transpose() {
        for (int r = 0; r < 4; r++) for (int c = 0; c < r; c++) {
            float t = m[4 * r + c];
            m[4 * r + c] = m[4 * c + r];
            m[4 * c + r] = t;
        }
    }
    public void postMultiply(Transform t) { M3g.mul(m, m, t.m); }
    public void postScale(float sx, float sy, float sz) {
        for (int r = 0; r < 16; r += 4) { m[r] *= sx; m[r + 1] *= sy; m[r + 2] *= sz; }
    }
    public void postTranslate(float tx, float ty, float tz) {
        for (int r = 0; r < 16; r += 4) m[r + 3] += m[r] * tx + m[r + 1] * ty + m[r + 2] * tz;
    }
    public void postRotate(float angle, float ax, float ay, float az) {
        if (angle == 0) return;
        if (ax == 0 && ay == 0 && az == 0) throw new IllegalArgumentException();
        float[] q = new float[4];
        M3g.quat(q, 0, angle, ax, ay, az);
        postRotateQuat(q[0], q[1], q[2], q[3]);
    }
    public void postRotateQuat(float qx, float qy, float qz, float qw) {
        if (qx == 0 && qy == 0 && qz == 0 && qw == 0) throw new IllegalArgumentException();
        float[] r = new float[16];
        M3g.compose(r, new float[] { 0, 0, 0, qx, qy, qz, qw, 1, 1, 1 }, null);
        M3g.mul(m, m, r);
    }
    public void transform(float[] v) {
        if (v.length % 4 != 0) throw new IllegalArgumentException();
        M3g.apply(m, v, v.length / 4);
    }
    public void transform(VertexArray in, float[] out, boolean w) {
        if (in.comps == 4) throw new IllegalArgumentException();
        if (out.length < 4 * in.count) throw new IllegalArgumentException();
        for (int i = 0; i < in.count; i++) {
            out[4 * i] = in.at(i, 0);
            out[4 * i + 1] = in.at(i, 1);
            out[4 * i + 2] = in.comps == 3 ? in.at(i, 2) : 0;
            out[4 * i + 3] = w ? 1 : 0;
        }
        M3g.apply(m, out, in.count);
    }
}
