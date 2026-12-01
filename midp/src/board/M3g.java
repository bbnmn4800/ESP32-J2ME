package board;

/* Native part of javax.microedition.m3g: renderer, matrices, conversions (espjvm/m3g). */
public final class M3g {
    /* st[] / f[] / o[] of draw() and rect(), see flint_native_m3g.cpp */
    public static final int POS_SIZE = 0, N_VERTS = 1, NRM_SIZE = 2, COL_COMPS = 3, DEF_COLOR = 4, FIRST = 5, MIN = 6, MAX = 7, FLAGS = 8,
        BLEND = 9, ALPHA_THR = 10, FOG = 11, FOG_COLOR = 12, AMBIENT = 13, DIFFUSE = 14, EMISSIVE = 15, SPECULAR = 16, N_LIGHTS = 17,
        N_TEX = 18, N_STRIPS = 19, TEX = 20, TEX_STRIDE = 12, ST_LEN = 44;
    public static final int CULL_FRONT = 1, CULL_BACK = 2, CW = 4, FLAT = 8, TWO_SIDED = 16, LOCAL_VIEW = 32, PERSP = 64, DEPTH_TEST = 128,
        DEPTH_WRITE = 256, COLOR_WRITE = 512, LIT = 1024, TRACK = 2048, HAS_BBOX = 4096;
    public static final int F_MV = 0, F_PROJ = 16, F_NRM = 32, F_BBOX = 41, F_DEPTH = 47, F_FOG = 49, F_SHINE = 52, F_ALPHA = 53,
        F_TEX = 54, F_LIGHTS = 70, LIGHT_STRIDE = 15, MAX_LIGHTS = 8, F_LEN = F_LIGHTS + MAX_LIGHTS * LIGHT_STRIDE;
    public static final int O_POS = 0, O_NRM = 1, O_COL = 2, O_IDX = 3, O_STRIPS = 4, O_TEX = 5, O_LEN = 11;

    public static native void target(byte[] color, int w, int h, int cx0, int cy0, int cx1, int cy1, boolean depth);
    public static native void viewport(int x, int y, int w, int h, float[] range);
    public static native void clear(int x0, int y0, int x1, int y1, boolean color, int rgb, boolean depth);
    public static native int draw(int[] st, float[] f, Object[] o);
    /** f[0..7] = x0, y0, x1, y1, z, u0, v0, u1 and f[8] = v1 (window coordinates, texels). */
    public static native void rect(int[] st, float[] f, float[] r, Object[] o);
    /** Draw what was stored; last = the end of the frame. Textures must not change before. */
    public static native void finish(boolean last);

    /** 4 x 4 row-major matrices; dst may be a source. */
    public static native void mul(float[] dst, float[] a, float[] b);
    public static native boolean invert(float[] dst, float[] m);
    /** n vectors of 4 components in place. */
    public static native void apply(float[] m, float[] v, int n);
    /** trs = tx, ty, tz, qx, qy, qz, qw, sx, sy, sz; m = T R S (generic, or null). */
    public static native void compose(float[] m, float[] trs, float[] generic);
    /** Axis and angle (degrees) -> unit quaternion at q[off]. */
    public static native void quat(float[] q, int off, float angle, float x, float y, float z);
    /** Unit quaternion at q[off] -> angle (degrees), x, y, z. */
    public static native void axis(float[] q, int off, float[] out);
    /** o[0..3] = interpolation of the quaternions at a[ai] and b[bi]. */
    public static native void slerp(float[] o, float[] a, int ai, float[] b, int bi, float t);
    /** Natural logarithm / exponential of a quaternion, for SQUAD: o = log(a^-1 b). */
    public static native void logDiff(float[] o, int oi, float[] a, int ai, float[] b, int bi);
    public static native void expMul(float[] o, int oi, float[] a, int ai, float[] e, int ei);
    /** Perspective / parallel projection: p = fovy or height, aspect, near, far. */
    public static native void projection(float[] m, boolean perspective, float[] p);
    /** Inverse transpose of the upper 3 x 3 part -> 9 values. */
    public static native void normalMatrix(float[] out, int off, float[] m);

    /** min x, y, z, max x, y, z of a byte[] / short[] with 3 components. */
    public static native void bounds(Object a, float[] out);
    /** Smallest and largest of idx[from .. from + n). */
    public static native void range(short[] idx, int[] minMax);
    public static native byte[] inflate(byte[] src, int off, int len, int size);
    /** Texels: n pixels of `comps` (1 - 4) bytes -> pix565 halfwords / ARGB words; kind = Image2D format. */
    public static native void to565(byte[] src, int off, int kind, int n, short[] dst, int dOff);
    public static native void toARGB(byte[] src, int off, int kind, int n, int[] dst, int dOff);
    /** Texels as they are drawn fastest; info = { format, log2 w, log2 h, block order, alpha on/off only, colour key }. */
    public static native Object optimize(Object px, int[] pal, int[] info, boolean alpha);
    /** Screen format (pix565 bytes) <-> texels. */
    public static native void screenTo565(byte[] src, short[] dst, int n);
    public static native void rgbToScreen(Object src, byte[] dst, int n);

    /** out (floats, 3 per vertex) = base + sum w[i] (target[i] - base) */
    public static native void morph(Object base, Object[] targets, float[] w, float[] out);
    public static native void morphColors(byte[] base, Object[] targets, float[] w, byte[] out);
    /** Skinning: for every bone b = { first vertex, count, weight } the matrix mats[16 b] is applied to p * scale + bias;
     *  unlisted vertices keep their place. normals: 3 x 3 part, no bias. */
    public static native void skin(Object pos, float[] scaleBias, int[] bones, float[] mats, float[] out, boolean normal);

    /** Ray against the triangles of a submesh. ray = origin, direction in array units; res = t, strip triangle, b1, b2 (in/out: t = limit). */
    public static native boolean pick(Object pos, short[] idx, int first, int[] strips, float[] ray, float[] res, int[] tri, int cull);

    private M3g() {}
}
