package javax.microedition.m3g;

import board.M3g;

public class TriangleStripArray extends IndexBuffer {
    short[] idx;                // null: first, first + 1, ...
    int first, min, max, total;
    int[] strips;

    public TriangleStripArray(int[] indices, int[] stripLengths) {
        int n = lengths(stripLengths);
        if (indices.length < n) throw new IllegalArgumentException();
        short[] t = new short[n];
        for (int i = 0; i < n; i++) {
            int v = indices[i];
            if (v < 0 || v > 65535) throw new IndexOutOfBoundsException();
            t[i] = (short) v;
        }
        init(t, 0);
    }
    public TriangleStripArray(int firstIndex, int[] stripLengths) {
        int n = lengths(stripLengths);
        if (firstIndex < 0 || firstIndex + n > 65535) throw new IndexOutOfBoundsException();
        init(null, firstIndex);
    }
    private TriangleStripArray() {}
    private int lengths(int[] l) {
        if (l.length == 0) throw new IllegalArgumentException();
        int n = 0;
        for (int i = 0; i < l.length; i++) { if (l[i] < 3) throw new IllegalArgumentException(); n += l[i]; }
        strips = new int[l.length];
        System.arraycopy(l, 0, strips, 0, l.length);
        total = n;
        return n;
    }
    private void init(short[] t, int f) {
        idx = t; first = f;
        if (t == null) { min = f; max = f + total - 1; }
        else { int[] r = new int[2]; M3g.range(t, r); min = r[0]; max = r[1]; }
    }
    public int getIndexCount() {                                // as a list of triangles
        int n = 0;
        for (int i = 0; i < strips.length; i++) n += 3 * (strips[i] - 2);
        return n;
    }
    public void getIndices(int[] out) {
        if (out.length < getIndexCount()) throw new IllegalArgumentException();
        int k = 0, at = 0;
        for (int i = 0; i < strips.length; at += strips[i++]) for (int t = 0; t < strips[i] - 2; t++) {
            int odd = t & 1;
            out[k++] = index(at + t + odd);
            out[k++] = index(at + t + 1 - odd);
            out[k++] = index(at + t + 2);
        }
    }
    int index(int i) { return idx == null ? first + i : idx[i] & 0xFFFF; }
    Object3D copy() {
        TriangleStripArray t = new TriangleStripArray();
        base(t);
        t.idx = idx; t.first = first; t.min = min; t.max = max; t.total = total; t.strips = strips;
        return t;
    }
}
