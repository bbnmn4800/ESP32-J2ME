package javax.microedition.m3g;

public class VertexBuffer extends Object3D {
    VertexArray pos, nrm, col, tc0, tc1;
    float posScale = 1, tcScale0 = 1, tcScale1 = 1;
    final float[] posBias = new float[3], tcBias0 = new float[3], tcBias1 = new float[3];
    int color = 0xFFFFFFFF;

    public VertexBuffer() {}

    public int getVertexCount() {
        VertexArray a = pos != null ? pos : nrm != null ? nrm : col != null ? col : tc0 != null ? tc0 : tc1;
        return a == null ? 0 : a.count;
    }
    private void check(VertexArray a, VertexArray old) {
        int n = 0;
        if (pos != null && pos != old) n = pos.count;
        else if (nrm != null && nrm != old) n = nrm.count;
        else if (col != null && col != old) n = col.count;
        else if (tc0 != null && tc0 != old) n = tc0.count;
        else if (tc1 != null && tc1 != old) n = tc1.count;
        if (n != 0 && a.count != n) throw new IllegalArgumentException("vertex count");
    }
    private static void bias(float[] d, float[] b, int n) {
        d[0] = d[1] = d[2] = 0;
        if (b != null) { if (b.length < n) throw new IllegalArgumentException(); for (int k = 0; k < n; k++) d[k] = b[k]; }
    }
    public void setPositions(VertexArray a, float scale, float[] b) {
        if (a != null) {
            if (a.comps != 3) throw new IllegalArgumentException();
            check(a, pos);
            bias(posBias, b, 3);
            posScale = scale;
        }
        pos = a;
    }
    public VertexArray getPositions(float[] sb) {
        if (sb != null && pos != null) {
            if (sb.length < 4) throw new IllegalArgumentException();
            sb[0] = posScale;
            System.arraycopy(posBias, 0, sb, 1, 3);
        }
        return pos;
    }
    public void setNormals(VertexArray a) {
        if (a != null) { if (a.comps != 3) throw new IllegalArgumentException(); check(a, nrm); }
        nrm = a;
    }
    public VertexArray getNormals() { return nrm; }
    public void setColors(VertexArray a) {
        if (a != null) { if (a.size != 1 || a.comps < 3) throw new IllegalArgumentException(); check(a, col); }
        col = a;
    }
    public VertexArray getColors() { return col; }
    public void setTexCoords(int i, VertexArray a, float scale, float[] b) {
        if (i < 0 || i > 1) throw new IndexOutOfBoundsException();
        if (a != null) {
            if (a.comps != 2 && a.comps != 3) throw new IllegalArgumentException();
            check(a, i == 0 ? tc0 : tc1);
            bias(i == 0 ? tcBias0 : tcBias1, b, a.comps);
            if (i == 0) tcScale0 = scale; else tcScale1 = scale;
        }
        if (i == 0) tc0 = a; else tc1 = a;
    }
    public VertexArray getTexCoords(int i, float[] sb) {
        if (i < 0 || i > 1) throw new IndexOutOfBoundsException();
        VertexArray a = i == 0 ? tc0 : tc1;
        if (sb != null && a != null) {
            if (sb.length < a.comps + 1) throw new IllegalArgumentException();
            sb[0] = i == 0 ? tcScale0 : tcScale1;
            System.arraycopy(i == 0 ? tcBias0 : tcBias1, 0, sb, 1, a.comps);
        }
        return a;
    }
    public void setDefaultColor(int argb) { color = argb; }
    public int getDefaultColor() { return color; }

    boolean animates(int p) { return p == AnimationTrack.ALPHA || p == AnimationTrack.COLOR; }
    void set(int p, float[] v, int n) {
        if (p == AnimationTrack.ALPHA) color = color & 0xFFFFFF | Material.byteOf(v[0]) << 24;
        else color = color & 0xFF000000 | Material.rgb(v);
    }
    int refs(Object3D[] r) {
        int n = ref(r, ref(r, ref(r, super.refs(r), pos), nrm), col);
        return ref(r, ref(r, n, tc0), tc1);
    }
    Object3D copy() {
        VertexBuffer v = new VertexBuffer();
        base(v);
        v.pos = pos; v.nrm = nrm; v.col = col; v.tc0 = tc0; v.tc1 = tc1; v.color = color;
        v.posScale = posScale; v.tcScale0 = tcScale0; v.tcScale1 = tcScale1;
        bias(v.posBias, posBias, 3); bias(v.tcBias0, tcBias0, 3); bias(v.tcBias1, tcBias1, 3);
        return v;
    }
}
