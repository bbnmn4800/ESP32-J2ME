package javax.microedition.m3g;

import board.M3g;

public class MorphingMesh extends Mesh {
    final VertexBuffer[] target;
    final float[] weight;
    private float[] pos, nrm;
    private byte[] col;

    public MorphingMesh(VertexBuffer b, VertexBuffer[] t, IndexBuffer[] i, Appearance[] a) { super(b, i, a); target = check(t); weight = new float[t.length]; }
    public MorphingMesh(VertexBuffer b, VertexBuffer[] t, IndexBuffer i, Appearance a) { super(b, i, a); target = check(t); weight = new float[t.length]; }
    private static VertexBuffer[] check(VertexBuffer[] t) {
        if (t.length == 0) throw new IllegalArgumentException();
        VertexBuffer[] c = new VertexBuffer[t.length];
        for (int i = 0; i < t.length; i++) { if (t[i] == null) throw new NullPointerException(); c[i] = t[i]; }
        return c;
    }
    public VertexBuffer getMorphTarget(int i) { if (i < 0 || i >= target.length) throw new IndexOutOfBoundsException(); return target[i]; }
    public int getMorphTargetCount() { return target.length; }
    public void setWeights(float[] w) { if (w.length < weight.length) throw new IllegalArgumentException(); System.arraycopy(w, 0, weight, 0, weight.length); }
    public void getWeights(float[] w) { if (w.length < weight.length) throw new IllegalArgumentException(); System.arraycopy(weight, 0, w, 0, weight.length); }

    private Object[] arrays(int what) {
        Object[] o = new Object[target.length];
        for (int i = 0; i < o.length; i++) {
            VertexBuffer t = target[i];
            VertexArray a = what == 0 ? t.pos : what == 1 ? t.nrm : t.col, base = what == 0 ? vb.pos : what == 1 ? vb.nrm : vb.col;
            if (a != null && a.count == base.count && a.comps == base.comps && a.size == base.size) o[i] = a.data();
        }
        return o;
    }
    float[] positions() {
        if (vb.pos == null) return null;
        if (pos == null) pos = new float[3 * vb.pos.count];
        M3g.morph(vb.pos.data(), arrays(0), weight, pos);
        M3g.skin(pos, new float[] { vb.posScale, vb.posBias[0], vb.posBias[1], vb.posBias[2] }, null, null, pos, false);
        return pos;
    }
    float[] normals() {
        if (vb.nrm == null) return null;
        if (nrm == null) nrm = new float[3 * vb.nrm.count];
        M3g.morph(vb.nrm.data(), arrays(1), weight, nrm);
        return nrm;
    }
    byte[] colors() {
        if (vb.col == null) return null;
        if (col == null) col = new byte[vb.col.b.length];
        M3g.morphColors(vb.col.b, arrays(2), weight, col);
        return col;
    }
    boolean animates(int p) { return p == AnimationTrack.MORPH_WEIGHTS || super.animates(p); }
    void set(int p, float[] v, int n) {
        if (p == AnimationTrack.MORPH_WEIGHTS) for (int i = 0; i < weight.length; i++) weight[i] = i < n ? v[i] : 0;
        else super.set(p, v, n);
    }
    int refs(Object3D[] r) {
        int n = super.refs(r);
        for (int i = 0; i < target.length; i++) n = ref(r, n, target[i]);
        return n;
    }
    Object3D copy() {
        MorphingMesh m = new MorphingMesh(vb, target, ib, app);
        base(m);
        m.setWeights(weight);
        return m;
    }
}
