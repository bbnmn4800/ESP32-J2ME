package javax.microedition.m3g;

import board.M3g;

public class VertexArray extends Object3D {
    final int count, comps, size;
    final byte[] b;
    final short[] s;
    private float[] box;                // of 3 components, made when it is needed

    public VertexArray(int numVertices, int numComponents, int componentSize) {
        if (numVertices < 1 || numVertices > 65535 || numComponents < 2 || numComponents > 4 || componentSize < 1 || componentSize > 2)
            throw new IllegalArgumentException();
        count = numVertices; comps = numComponents; size = componentSize;
        b = size == 1 ? new byte[count * comps] : null;
        s = size == 2 ? new short[count * comps] : null;
    }
    private void check(int first, int n, int have) {
        if (n < 0 || have < n * comps) throw new IllegalArgumentException();
        if (first < 0 || first + n > count) throw new IndexOutOfBoundsException();
    }
    public void set(int first, int n, byte[] v) {
        if (size != 1) throw new IllegalStateException();
        check(first, n, v.length);
        System.arraycopy(v, 0, b, first * comps, n * comps);
        box = null;
    }
    public void set(int first, int n, short[] v) {
        if (size != 2) throw new IllegalStateException();
        check(first, n, v.length);
        System.arraycopy(v, 0, s, first * comps, n * comps);
        box = null;
    }
    public void get(int first, int n, byte[] v) {
        if (size != 1) throw new IllegalStateException();
        check(first, n, v.length);
        System.arraycopy(b, first * comps, v, 0, n * comps);
    }
    public void get(int first, int n, short[] v) {
        if (size != 2) throw new IllegalStateException();
        check(first, n, v.length);
        System.arraycopy(s, first * comps, v, 0, n * comps);
    }
    public int getVertexCount() { return count; }
    public int getComponentCount() { return comps; }
    public int getComponentType() { return size; }

    Object data() { return size == 1 ? (Object) b : s; }
    int at(int i, int c) { return size == 1 ? b[i * comps + c] : s[i * comps + c]; }
    float[] box() {
        if (box == null) { float[] t = new float[6]; M3g.bounds(data(), t); box = t; }
        return box;
    }
    Object3D copy() {
        VertexArray v = new VertexArray(count, comps, size);
        base(v);
        System.arraycopy(data(), 0, v.data(), 0, count * comps);
        return v;
    }
}
