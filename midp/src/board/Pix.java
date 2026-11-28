package board;

/* Native pixel conversions for lcdui.Image / Graphics (espjvm/j2me/flint_native_pix.cpp):
 * the per-pixel loops are far too slow in the bytecode interpreter. */
public final class Pix {
    /** ARGB int[] region -> image bytes (RGB565 BE BGR [+ 4-bit alpha plane]). */
    public static native void pack(int[] src, int off, int scan, int w, int h, byte[] dst, boolean alpha);
    /** image bytes region -> ARGB int[] */
    public static native void unpack(byte[] src, int imgW, int imgH, boolean alpha,
                                     int x, int y, int w, int h, int[] dst, int off, int scan);
    /** image region -> new transformed image bytes (MIDP Sprite transform 0..7) */
    public static native void transform(byte[] src, int imgW, int imgH, boolean alpha,
                                        int sx, int sy, int sw, int sh, int t, byte[] dst);
    /** Filled polygon into an RGB565 buffer; clip in device coords, (tx,ty) = translation. */
    public static native void fillPoly(byte[] buf, int bufW, int bufH, int cx, int cy, int cw, int ch,
                                       int tx, int ty, int[] xs, int xo, int[] ys, int yo, int n, int c565);
    /** Filled triangle, device coords. */
    public static native void fillTri(byte[] buf, int bufW, int bufH, int cx, int cy, int cw, int ch,
                                      int x1, int y1, int x2, int y2, int x3, int y3, int c565);
    /** Image region -> buffer at device (dx,dy), clipped, with 4-bit alpha when present. */
    public static native void blit(byte[] dst, int dstW, int dstH, int cx, int cy, int cw, int ch,
                                   byte[] src, int srcW, int srcH, boolean alpha,
                                   int sx, int sy, int sw, int sh, int dx, int dy);
    private Pix() {}
}
