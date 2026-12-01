package javax.microedition.m3g;

import board.M3g;

public class RayIntersection {
    private Node node;
    private float distance;
    private int submesh;
    private final float[] ray = { 0, 0, 0, 0, 0, 1 }, normal = { 0, 0, 1 }, s = new float[2], t = new float[2];

    public RayIntersection() {}
    public Node getIntersected() { return node; }
    public float getDistance() { return distance; }
    public int getSubmeshIndex() { return submesh; }
    public float getTextureS(int i) { if (i < 0 || i > 1) throw new IndexOutOfBoundsException(); return s[i]; }
    public float getTextureT(int i) { if (i < 0 || i > 1) throw new IndexOutOfBoundsException(); return t[i]; }
    public float getNormalX() { return normal[0]; }
    public float getNormalY() { return normal[1]; }
    public float getNormalZ() { return normal[2]; }
    public void getRay(float[] r) { if (r.length < 6) throw new IllegalArgumentException(); System.arraycopy(ray, 0, r, 0, 6); }

    /* res = distance, b1, b2 of the hit; tri = position in the index list of its first vertex, submesh */
    void fill(Node n, float[] res, int[] tri, float[] r, Group from, Camera cam) {
        node = n;
        distance = res[0];
        submesh = tri[1];
        for (int k = 0; k < 3; k++) { ray[k] = r[k]; ray[3 + k] = r[4 + k]; }
        Mesh m = (Mesh) n;
        TriangleStripArray ts = (TriangleStripArray) m.ib[submesh];
        int a = ts.index(tri[0]), b = ts.index(tri[0] + 1), c = ts.index(tri[0] + 2);
        float b1 = res[1], b2 = res[2], b0 = 1 - b1 - b2;
        VertexBuffer v = m.vb;
        for (int i = 0; i < 2; i++) {
            VertexArray x = i == 0 ? v.tc0 : v.tc1;
            s[i] = t[i] = 0;
            if (x == null) continue;
            float[] p = { 0, 0, 0, 1 };
            float sc = i == 0 ? v.tcScale0 : v.tcScale1;
            float[] bi = i == 0 ? v.tcBias0 : v.tcBias1;
            for (int k = 0; k < x.comps; k++) p[k] = (b0 * x.at(a, k) + b1 * x.at(b, k) + b2 * x.at(c, k)) * sc + bi[k];
            Appearance ap = m.app[submesh];
            Texture2D tx = ap == null ? null : i == 0 ? ap.tex0 : ap.tex1;
            if (tx != null) M3g.apply(tx.local(), p, 1);
            float q = p[3] != 0 ? 1 / p[3] : 1;
            s[i] = p[0] * q; t[i] = p[1] * q;
        }
        if (v.nrm != null) {
            float l = 0;
            for (int k = 0; k < 3; k++) { normal[k] = b0 * v.nrm.at(a, k) + b1 * v.nrm.at(b, k) + b2 * v.nrm.at(c, k); l += normal[k] * normal[k]; }
            if (l > 0) { l = 1 / (float) Math.sqrt(l); for (int k = 0; k < 3; k++) normal[k] *= l; }
        }
        else { normal[0] = normal[1] = 0; normal[2] = 1; }
    }
}
