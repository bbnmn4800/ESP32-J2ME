package javax.microedition.m3g;

import board.M3g;

public abstract class Node extends Transformable {
    public static final int NONE = 144, ORIGIN = 145, X_AXIS = 146, Y_AXIS = 147, Z_AXIS = 148;

    Node parent;
    boolean rendering = true, picking = true;
    float alpha = 1;
    int scope = -1;
    Node zRef, yRef;
    int zTarget = NONE, yTarget = NONE;

    /* set by Graphics3D while it walks through the tree: node -> camera, alpha with the ancestors' */
    final float[] view = new float[16];
    float fullAlpha;

    Node() {}

    public void setRenderingEnable(boolean e) { rendering = e; }
    public boolean isRenderingEnabled() { return rendering; }
    public void setPickingEnable(boolean e) { picking = e; }
    public boolean isPickingEnabled() { return picking; }
    public void setAlphaFactor(float a) {
        if (a < 0 || a > 1) throw new IllegalArgumentException();
        alpha = a;
    }
    public float getAlphaFactor() { return alpha; }
    public void setScope(int s) { scope = s; }
    public int getScope() { return scope; }
    public Node getParent() { return parent; }

    Node root() {
        Node n = this;
        while (n.parent != null) n = n.parent;
        return n;
    }
    /** Transformation from this node to its root. */
    void toRoot(float[] m) {
        System.arraycopy(local(), 0, m, 0, 16);
        for (Node n = parent; n != null; n = n.parent) M3g.mul(m, n.local(), m);
    }
    boolean to(Node target, float[] m) {
        if (target == this) { Transform.identity(m); return true; }
        if (root() != target.root()) return false;
        float[] t = new float[16];
        toRoot(m);
        target.toRoot(t);
        if (!M3g.invert(t, t)) throw new ArithmeticException("singular");
        M3g.mul(m, t, m);
        return true;
    }
    public boolean getTransformTo(Node target, Transform t) {
        if (target == null || t == null) throw new NullPointerException();
        float[] m = new float[16];
        if (!to(target, m)) return false;
        System.arraycopy(m, 0, t.m, 0, 16);
        return true;
    }

    public void setAlignment(Node zRef, int zTarget, Node yRef, int yTarget) {
        if (zTarget < NONE || zTarget > Z_AXIS || yTarget < NONE || yTarget > Z_AXIS) throw new IllegalArgumentException();
        if (zRef == this || yRef == this || (zRef == yRef && zRef != null && zTarget == yTarget && zTarget != NONE)) throw new IllegalArgumentException();
        this.zRef = zRef; this.zTarget = zTarget;
        this.yRef = yRef; this.yTarget = yTarget;
    }
    public Node getAlignmentReference(int axis) {
        if (axis == Z_AXIS) return zRef;
        if (axis == Y_AXIS) return yRef;
        throw new IllegalArgumentException();
    }
    public int getAlignmentTarget(int axis) {
        if (axis == Z_AXIS) return zTarget;
        if (axis == Y_AXIS) return yTarget;
        throw new IllegalArgumentException();
    }

    public final void align(Node ref) {
        if (ref != null && ref.root() != root()) throw new IllegalArgumentException();
        alignAll(ref == null ? this : ref);
    }
    void alignAll(Node ref) { alignThis(ref); }

    /* The orientation is replaced by one that turns the Z axis towards zTarget, then around Z so that the Y axis
     * comes as close to yTarget as possible (see the specification of Node.align). */
    void alignThis(Node ref) {
        if (zTarget == NONE && yTarget == NONE) return;
        if (parent == null) return;
        float[] q = { 0, 0, 0, 1 };
        if (zTarget != NONE) {
            float[] t = target(zRef == null ? ref : zRef, zTarget);
            turn(q, t[0], t[1], t[2], false);
        }
        if (yTarget != NONE) {
            float[] t = target(yRef == null ? ref : yRef, yTarget);
            if (zTarget == NONE) turn(q, t[0], t[1], t[2], true);
            else {
                /* into the frame after the first rotation, projected on its XY plane */
                float[] r = new float[16], v = { t[0], t[1], t[2], 0 };
                M3g.compose(r, new float[] { 0, 0, 0, -q[0], -q[1], -q[2], q[3], 1, 1, 1 }, null);
                M3g.apply(r, v, 1);
                if (v[0] != 0 || v[1] != 0) {
                    float a = -(float) Math.atan2(v[0], v[1]) / 2;
                    float s = (float) Math.sin(a), c = (float) Math.cos(a);
                    float x = q[0], y = q[1], z = q[2], w = q[3];            // q * (0, 0, s, c)
                    q[0] = x * c + y * s; q[1] = y * c - x * s; q[2] = z * c + w * s; q[3] = w * c - z * s;
                }
            }
        }
        System.arraycopy(q, 0, trs, 3, 4);
        changed();
    }
    /* The target point or direction in the coordinates of this node without its rotation (and scale). */
    private float[] target(Node ref, int what) {
        float[] m = new float[16], v = new float[4];
        if (ref == this && what == ORIGIN) return v;
        if (root() != ref.root()) throw new IllegalStateException();
        if (ref == parent) Transform.identity(m);
        else if (!ref.to(parent, m)) throw new IllegalStateException();
        switch (what) {
            case ORIGIN: v[3] = 1; break;
            case X_AXIS: v[0] = 1; break;
            case Y_AXIS: v[1] = 1; break;
            default: v[2] = 1; break;
        }
        M3g.apply(m, v, 1);
        if (what == ORIGIN) { v[0] -= trs[0]; v[1] -= trs[1]; v[2] -= trs[2]; }
        return v;
    }
    /* Shortest rotation of the +Z (or +Y) axis onto a direction. */
    private static void turn(float[] q, float x, float y, float z, boolean fromY) {
        float l = (float) Math.sqrt(x * x + y * y + z * z);
        if (l == 0) return;
        x /= l; y /= l; z /= l;
        float d = fromY ? y : z;
        if (d < -0.99999f) { q[0] = 1; q[1] = q[2] = q[3] = 0; return; }
        if (fromY) { q[0] = z; q[1] = 0; q[2] = -x; } else { q[0] = -y; q[1] = x; q[2] = 0; }   // axis x target
        q[3] = 1 + d;
        l = 1 / (float) Math.sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        q[0] *= l; q[1] *= l; q[2] *= l; q[3] *= l;
    }

    boolean animates(int p) { return p == AnimationTrack.ALPHA || p == AnimationTrack.PICKABILITY || p == AnimationTrack.VISIBILITY || super.animates(p); }
    void set(int p, float[] v, int n) {
        switch (p) {
            case AnimationTrack.ALPHA: alpha = v[0] < 0 ? 0 : v[0] > 1 ? 1 : v[0]; break;
            case AnimationTrack.PICKABILITY: picking = v[0] >= 0.5f; break;
            case AnimationTrack.VISIBILITY: rendering = v[0] >= 0.5f; break;
            default: super.set(p, v, n);
        }
    }
    void base(Object3D o) { super.base(o); nodeOf((Node) o); }
    void baseOfNode(Node o) { baseOfTransformable(o); nodeOf(o); }
    private void nodeOf(Node n) {
        n.rendering = rendering; n.picking = picking; n.alpha = alpha; n.scope = scope;
        n.zRef = zRef; n.yRef = yRef; n.zTarget = zTarget; n.yTarget = yTarget;
    }
    /** After duplicate(): references to nodes that were duplicated, too. */
    void remap(java.util.Hashtable map) {
        if (zRef != null && map.get(zRef) != null) zRef = (Node) map.get(zRef);
        if (yRef != null && map.get(yRef) != null) yRef = (Node) map.get(yRef);
    }
    static void adopt(Node parent, Node child) {
        if (child == null) throw new NullPointerException();
        if (child == parent || child instanceof World) throw new IllegalArgumentException();
        if (child.parent != null && child.parent != parent) throw new IllegalArgumentException("has a parent");
        for (Node n = parent; n != null; n = n.parent) if (n == child) throw new IllegalArgumentException("cycle");
    }
}
