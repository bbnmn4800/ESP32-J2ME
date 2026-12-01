package javax.microedition.m3g;

import board.M3g;

public class Mesh extends Node {
    VertexBuffer vb;
    IndexBuffer[] ib;
    Appearance[] app;

    public Mesh(VertexBuffer v, IndexBuffer[] i, Appearance[] a) {
        if (v == null) throw new NullPointerException();
        if (i.length == 0 || (a != null && a.length < i.length)) throw new IllegalArgumentException();
        for (int k = 0; k < i.length; k++) if (i[k] == null) throw new NullPointerException();
        vb = v;
        ib = new IndexBuffer[i.length];
        System.arraycopy(i, 0, ib, 0, i.length);
        app = new Appearance[i.length];
        if (a != null) System.arraycopy(a, 0, app, 0, i.length);
    }
    public Mesh(VertexBuffer v, IndexBuffer i, Appearance a) {
        if (v == null || i == null) throw new NullPointerException();
        vb = v;
        ib = new IndexBuffer[] { i };
        app = new Appearance[] { a };
    }
    public int getSubmeshCount() { return ib.length; }
    public IndexBuffer getIndexBuffer(int i) { if (i < 0 || i >= ib.length) throw new IndexOutOfBoundsException(); return ib[i]; }
    public VertexBuffer getVertexBuffer() { return vb; }
    public Appearance getAppearance(int i) { if (i < 0 || i >= ib.length) throw new IndexOutOfBoundsException(); return app[i]; }
    public void setAppearance(int i, Appearance a) { if (i < 0 || i >= ib.length) throw new IndexOutOfBoundsException(); app[i] = a; }

    /** Deformed meshes: 3 floats per vertex in mesh coordinates (scale and bias applied), or null. */
    float[] positions() { return null; }
    float[] normals() { return null; }
    byte[] colors() { return null; }

    /* m: this mesh -> the group pick() was called for */
    void pick(float[] m, float[] ray, float[] res, int[] tri, Object[] hit) {
        if (vb.pos == null) return;
        float[] inv = new float[16], r = new float[8];
        if (!M3g.invert(inv, m)) return;
        System.arraycopy(ray, 0, r, 0, 8);
        M3g.apply(inv, r, 2);
        float[] p = positions();
        if (p == null) {                                // into array units (the direction keeps its parameter)
            float k = 1 / vb.posScale;
            for (int c = 0; c < 3; c++) { r[c] = (r[c] - vb.posBias[c]) * k; r[4 + c] *= k; }
        }
        for (int i = 0; i < ib.length; i++) {
            if (app[i] == null) continue;
            TriangleStripArray t = (TriangleStripArray) ib[i];
            PolygonMode pm = app[i].poly;
            int cull = 1;                               // 0 none, 1 back, 2 front; + 4 = clockwise winding
            if (pm != null) cull = (pm.culling == PolygonMode.CULL_NONE ? 0 : pm.culling == PolygonMode.CULL_BACK ? 1 : 2) + (pm.winding == PolygonMode.WINDING_CW ? 4 : 0);
            if (M3g.pick(p != null ? (Object) p : vb.pos.data(), t.idx, t.first, t.strips, r, res, tri, cull)) {
                tri[1] = i;
                hit[0] = this;
            }
        }
    }
    int animateRefs(int time, int mark, int valid) {
        valid = sub(vb, time, mark, valid);
        for (int i = 0; i < app.length; i++) valid = sub(app[i], time, mark, valid);
        return valid;
    }
    int refs(Object3D[] r) {
        int n = ref(r, super.refs(r), vb);
        for (int i = 0; i < ib.length; i++) { n = ref(r, n, ib[i]); n = ref(r, n, app[i]); }
        return n;
    }
    Object3D copy() { Mesh m = new Mesh(vb, ib, app); base(m); return m; }
}
