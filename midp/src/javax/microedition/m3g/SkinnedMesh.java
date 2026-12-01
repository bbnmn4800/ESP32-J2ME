package javax.microedition.m3g;

import board.M3g;

public class SkinnedMesh extends Mesh {
    Group skeleton;
    private Node[] bone = new Node[4];              // per transform
    private float[][] rest = new float[4][];        // mesh -> bone when it was added
    private int[] def = new int[12];                // first vertex, count, weight
    private int n;
    private float[] pos, nrm;

    public SkinnedMesh(VertexBuffer v, IndexBuffer[] i, Appearance[] a, Group s) { super(v, i, a); setSkeleton(s); }
    public SkinnedMesh(VertexBuffer v, IndexBuffer i, Appearance a, Group s) { super(v, i, a); setSkeleton(s); }
    private void setSkeleton(Group s) {
        if (s == null) throw new NullPointerException();
        if (s instanceof World || s.parent != null) throw new IllegalArgumentException();
        skeleton = s;
        s.parent = this;
    }
    public Group getSkeleton() { return skeleton; }
    private boolean isBone(Node b) {
        for (Node p = b; p != null; p = p.parent) if (p == skeleton) return true;
        return false;
    }
    public void addTransform(Node b, int weight, int first, int count) {
        if (b == null) throw new NullPointerException();
        if (!isBone(b) || weight <= 0 || count <= 0) throw new IllegalArgumentException();
        if (first < 0 || first + count > 65535) throw new IndexOutOfBoundsException();
        float[] m = new float[16];
        if (!to(b, m)) throw new IllegalArgumentException();
        add(b, m, weight, first, count);
    }
    private void add(Node b, float[] m, int weight, int first, int count) {
        if (n == bone.length) {
            Node[] nb = new Node[2 * n]; float[][] nr = new float[2 * n][]; int[] nd = new int[6 * n];
            System.arraycopy(bone, 0, nb, 0, n); System.arraycopy(rest, 0, nr, 0, n); System.arraycopy(def, 0, nd, 0, 3 * n);
            bone = nb; rest = nr; def = nd;
        }
        bone[n] = b; rest[n] = m;
        def[3 * n] = first; def[3 * n + 1] = count; def[3 * n + 2] = weight;
        n++;
    }
    public void getBoneTransform(Node b, Transform t) {
        if (b == null || t == null) throw new NullPointerException();
        if (!isBone(b)) throw new IllegalArgumentException();
        for (int i = 0; i < n; i++) if (bone[i] == b) { System.arraycopy(rest[i], 0, t.m, 0, 16); return; }
        t.setIdentity();
    }
    public int getBoneVertices(Node b, int[] indices, float[] weights) {
        if (b == null) throw new NullPointerException();
        if (!isBone(b)) throw new IllegalArgumentException();
        int c = vb.getVertexCount(), k = 0;
        float[] mine = new float[c], all = new float[c];
        for (int i = 0; i < n; i++) for (int v = def[3 * i]; v < def[3 * i] + def[3 * i + 1] && v < c; v++) {
            all[v] += def[3 * i + 2];
            if (bone[i] == b) mine[v] += def[3 * i + 2];
        }
        for (int v = 0; v < c; v++) if (mine[v] > 0) {
            if (indices != null) indices[k] = v;
            if (weights != null) weights[k] = mine[v] / all[v];
            k++;
        }
        return k;
    }
    private float[] mats() {
        float[] m = new float[16 * n], t = new float[16];
        for (int i = 0; i < n; i++) {
            bone[i].to(this, t);
            M3g.mul(t, t, rest[i]);
            System.arraycopy(t, 0, m, 16 * i, 16);
        }
        return m;
    }
    private int[] bones() { int[] d = new int[3 * n]; System.arraycopy(def, 0, d, 0, 3 * n); return d; }
    float[] positions() {
        if (vb.pos == null) return null;
        if (pos == null) pos = new float[3 * vb.pos.count];
        M3g.skin(vb.pos.data(), new float[] { vb.posScale, vb.posBias[0], vb.posBias[1], vb.posBias[2] }, bones(), mats(), pos, false);
        return pos;
    }
    float[] normals() {
        if (vb.nrm == null) return null;
        if (nrm == null) nrm = new float[3 * vb.nrm.count];
        M3g.skin(vb.nrm.data(), new float[] { 1, 0, 0, 0 }, bones(), mats(), nrm, true);
        return nrm;
    }
    void alignAll(Node ref) { super.alignAll(ref); skeleton.alignAll(ref); }
    int animateRefs(int time, int mark, int valid) { return sub(skeleton, time, mark, super.animateRefs(time, mark, valid)); }
    int refs(Object3D[] r) { return ref(r, super.refs(r), skeleton); }
    Object3D copy() {
        SkinnedMesh m = new SkinnedMesh(vb, ib, app, (Group) skeleton.copy());
        base(m);
        for (int i = 0; i < n; i++) m.add(bone[i], rest[i], def[3 * i + 2], def[3 * i], def[3 * i + 1]);
        return m;
    }
    void remap(java.util.Hashtable map) {
        super.remap(map);
        for (int i = 0; i < n; i++) if (map.get(bone[i]) != null) bone[i] = (Node) map.get(bone[i]);
    }
}
