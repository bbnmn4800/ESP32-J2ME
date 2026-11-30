package board;

/* Native drawing and pixel conversion for lcdui.Image / Graphics (espjvm/j2me/flint_native_pix.cpp).
 * `st` is the Graphics state array: { width, height, clip x, y, w, h (device coordinates), translate x, y,
 * colour 0xRRGGBB, dotted stroke }. Coordinates are user coordinates. */
public final class Pix {
    /** ARGB int[] region -> image bytes (565 pixels [+ 4-bit alpha plane], see pix565.h). */
    public static native void pack(int[] src, int off, int scan, int w, int h, byte[] dst, boolean alpha);
    /** image bytes region -> ARGB int[] */
    public static native void unpack(byte[] src, int imgW, int imgH, boolean alpha,
                                     int x, int y, int w, int h, int[] dst, int off, int scan);
    /** image region -> new transformed image bytes (MIDP Sprite transform 0..7) */
    public static native void transform(byte[] src, int imgW, int imgH, boolean alpha,
                                        int sx, int sy, int sw, int sh, int t, byte[] dst);

    /** The runs of equal opacity in each row of an image with an alpha plane (see flint_native_pix.cpp). */
    public static native int[] spans(byte[] src, int imgW, int imgH);
    /** Image region with MIDP transform and anchor, clipped. spans: null = the image is opaque. */
    public static native void drawRegion(byte[] buf, int[] st, byte[] src, int[] spans, int srcW, int srcH,
                                         int sx, int sy, int sw, int sh, int transform, int dx, int dy, int anchor);
    /** Pixel-level collision of two image regions: see Image.overlap. */
    public static native boolean overlap(byte[] a, byte[] b, int[] params);
    public static native void drawRGB(byte[] buf, int[] st, int[] rgb, int off, int scan, int x, int y, int w, int h, boolean alpha);
    /** Nokia DirectGraphics.drawPixels: format = 4444, 444, 1555, 555 or 565. */
    public static native void drawShorts(byte[] buf, int[] st, short[] px, int off, int scan, int x, int y, int w, int h, int format, boolean alpha);
    public static native void fillRect(byte[] buf, int[] st, int x, int y, int w, int h);
    public static native void drawRect(byte[] buf, int[] st, int x, int y, int w, int h);
    public static native void drawLine(byte[] buf, int[] st, int x1, int y1, int x2, int y2);
    public static native void fillTri(byte[] buf, int[] st, int x1, int y1, int x2, int y2, int x3, int y3);
    public static native void fillPoly(byte[] buf, int[] st, int[] xs, int xo, int[] ys, int yo, int n);
    public static native void fillArc(byte[] buf, int[] st, int x, int y, int w, int h, int start, int arc);
    public static native void drawArc(byte[] buf, int[] st, int x, int y, int w, int h, int start, int arc);
    public static native void roundRect(byte[] buf, int[] st, int x, int y, int w, int h, int aw, int ah, boolean fill);
    /** Text with a files/fonts/*.fnt font; (x, y) = top left. */
    public static native void drawText(byte[] buf, int[] st, byte[] font, String s, int x, int y);
    public static native int textWidth(byte[] font, String s, int off, int len);
    /** Zeroed pixel buffer in fast internal RAM if it fits. */
    public static native byte[] newScreen(int bytes);
    private Pix() {}
}
