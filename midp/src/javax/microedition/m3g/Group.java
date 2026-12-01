package javax.microedition.m3g;

import board.M3g;

public class Group extends Node {
    Node[] child = new Node[4];
    int n;

    public Group() {}

    public void addChild(Node c) {
        adopt(this, c);
        if (c.parent == this) return;
        add(c);
    }
    void add(Node c) {
        if (n == child.length) {
            Node[] t = new Node[2 * n];
            System.arraycopy(child, 0, t, 0, n);
            child = t;
        }
        child[n++] = c;
        c.parent = this;
    }
    public void removeChild(Node c) {
        if (c == null || c.parent != this) return;
        for (int i = 0; i < n; i++) if (child[i] == c) {
            System.arraycopy(child, i + 1, child, i, n - i - 1);
            child[--n] = null;
            c.parent = null;
            return;
        }
    }
    public int getChildCount() { return n; }
    public Node getChild(int i) {
        if (i < 0 || i >= n) throw new IndexOutOfBoundsException();
        return child[i];
    }

    /* ---- picking ---- */
    public boolean pick(int scope, float ox, float oy, float oz, float dx, float dy, float dz, RayIntersection ri) {
        if (dx == 0 && dy == 0 && dz == 0) throw new IllegalArgumentException();
        return pick(scope, new float[] { ox, oy, oz, 1, dx, dy, dz, 0 }, 1e30f, null, ri);
    }
    public boolean pick(int scope, float x, float y, Camera camera, RayIntersection ri) {
        if (camera == null) throw new NullPointerException();
        float[] c = new float[16], p = new float[16], t = new float[16];
        camera.projection(p);
        if (!camera.to(this, c)) throw new IllegalStateException("camera not in this tree");
        if (!M3g.invert(t, p)) throw new IllegalStateException();
        float[] v = { 2 * x - 1, 1 - 2 * y, -1, 1, 2 * x - 1, 1 - 2 * y, 1, 1 };
        M3g.apply(t, v, 2);
        for (int k = 0; k < 8; k += 4) { float w = 1 / v[k + 3]; v[k] *= w; v[k + 1] *= w; v[k + 2] *= w; v[k + 3] = 1; }
        M3g.apply(c, v, 2);
        for (int k = 0; k < 4; k++) v[4 + k] = k == 3 ? 0 : v[4 + k] - v[k];
        return pick(scope, v, 1, camera, ri);
    }
    private boolean pick(int scope, float[] ray, float max, Camera cam, RayIntersection ri) {
        float[] res = { max, 0, 0 };
        int[] tri = new int[2];
        Object[] hit = new Object[1];
        float[] m = new float[16];
        Transform.identity(m);
        for (int i = 0; i < n; i++) walk(child[i], scope, ray, m, res, tri, hit, cam);
        if (hit[0] == null) return false;
        if (ri != null) ri.fill((Node) hit[0], res, tri, ray, this, cam);
        return true;
    }
    private static void walk(Node o, int scope, float[] ray, float[] parent, float[] res, int[] tri, Object[] hit, Camera cam) {
        if (!o.picking) return;
        float[] m = new float[16];
        M3g.mul(m, parent, o.local());
        if (o instanceof Group) {
            Group g = (Group) o;
            for (int i = 0; i < g.n; i++) walk(g.child[i], scope, ray, m, res, tri, hit, cam);
        }
        else if (o instanceof Mesh && (o.scope & scope) != 0) ((Mesh) o).pick(m, ray, res, tri, hit);
    }

    void alignAll(Node ref) {
        super.alignAll(ref);
        for (int i = 0; i < n; i++) child[i].alignAll(ref);
    }
    int animateRefs(int time, int mark, int valid) {
        for (int i = 0; i < n; i++) valid = sub(child[i], time, mark, valid);
        return valid;
    }
    int refs(Object3D[] r) {
        int k = super.refs(r);
        for (int i = 0; i < n; i++) k = ref(r, k, child[i]);
        return k;
    }
    /* Loader: hand what was read for a base class over to the real object. */
    void baseObject(Object3D o) { super.baseOf3D(o); }
    void base1(Transformable o) { super.baseOfTransformable(o); }
    void base0(Node o) { super.baseOfNode(o); }

    Object3D copy() { Group g = new Group(); base(g); return g; }
    void base(Object3D o) {
        super.base(o);
        for (int i = 0; i < n; i++) ((Group) o).add((Node) child[i].copy());
    }
}
