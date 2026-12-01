package javax.microedition.m3g;

import board.M3g;

/* Texels are kept in the form the renderer reads: bytes + palette where the image had a palette (or only one
 * channel), pix565 halfwords for RGB, ARGB words for images with colour and alpha. */
public class Image2D extends Object3D {
    public static final int ALPHA = 96, LUMINANCE = 97, LUMINANCE_ALPHA = 98, RGB = 99, RGBA = 100;

    final int format, w, h;
    final boolean mutable;
    Object px;                          // byte[], short[] or int[]
    int[] pal;                          // byte[]: ARGB colours
    private Image2D padded;             // not a power of two: a copy that is (sprites, backgrounds)
    /* for the renderer (power of two only): the texels, their format, and flags; immutable images are rearranged */
    private Object tex;
    int fmt, texFlags, key;

    Object texels() {
        if (tex != null) return tex;
        fmt = px instanceof byte[] ? 0 : px instanceof short[] ? 1 : 2;
        if (mutable) return tex = px;
        int[] info = { fmt, log2(w), log2(h), 0, 0, 0 };
        tex = M3g.optimize(px, pal, info, format == RGBA || format == LUMINANCE_ALPHA);
        fmt = info[0];
        texFlags = info[3] | info[4] << 1;
        key = info[5];
        if (tex != px) px = null;                       // (nobody reads an immutable image back)
        return tex;
    }

    private Image2D(int format, int w, int h, boolean mutable, int dummy) {
        if (format < ALPHA || format > RGBA || w <= 0 || h <= 0) throw new IllegalArgumentException();
        this.format = format; this.w = w; this.h = h; this.mutable = mutable;
    }
    /** Mutable, opaque white. */
    public Image2D(int format, int w, int h) {
        this(format, w, h, true, 0);
        alloc();
        byte[] row = new byte[w * bytes(format)];
        for (int i = 0; i < row.length; i++) row[i] = -1;
        for (int y = 0; y < h; y++) store(row, 0, w, y * w);
    }
    public Image2D(int format, int w, int h, byte[] image) {
        this(format, w, h, false, 0);
        if (image.length < w * h * bytes(format)) throw new IllegalArgumentException();
        alloc();
        store(image, 0, w * h, 0);
    }
    public Image2D(int format, int w, int h, byte[] image, byte[] palette) {
        this(format, w, h, false, 0);
        int c = bytes(format);
        if (image.length < w * h || palette.length < 256 * c) throw new IllegalArgumentException();
        init(image, palette, c);
    }
    public Image2D(int format, Object image) { this(format, (javax.microedition.lcdui.Image) image); }
    private Image2D(int format, javax.microedition.lcdui.Image im) {
        this(format, im.getWidth(), im.getHeight(), false, 0);
        alloc();
        int[] row = new int[w];
        byte[] b = new byte[w * bytes(format)];
        for (int y = 0; y < h; y++) {
            im.getRGB(row, 0, w, 0, y, w, 1);
            for (int x = 0, k = 0; x < w; x++) {
                int v = row[x], l = ((v >> 16 & 255) + (v >> 8 & 255) + (v & 255)) / 3;
                switch (format) {
                    case ALPHA: b[k++] = (byte) (v >>> 24); break;
                    case LUMINANCE: b[k++] = (byte) l; break;
                    case LUMINANCE_ALPHA: b[k++] = (byte) l; b[k++] = (byte) (v >>> 24); break;
                    default:
                        b[k++] = (byte) (v >> 16); b[k++] = (byte) (v >> 8); b[k++] = (byte) v;
                        if (format == RGBA) b[k++] = (byte) (v >>> 24);
                }
            }
            store(b, 0, w, y * w);
        }
    }
    private Image2D(Image2D o, int w, int h) {
        this(o.format, w, h, false, 0);
        pal = o.pal;
        Object s = o.px;
        Object d = s instanceof byte[] ? (Object) new byte[w * h] : s instanceof short[] ? (Object) new short[w * h] : (Object) new int[w * h];
        for (int y = 0; y < h; y++) System.arraycopy(s, Math.min(y, o.h - 1) * o.w, d, y * w, Math.min(w, o.w));
        px = d;
    }
    /** From a file: raw or with a palette of any size. */
    static Image2D load(int format, int w, int h, byte[] pixels, byte[] palette) {
        Image2D i = new Image2D(format, w, h, false, 0);
        if (palette == null || palette.length == 0) { i.alloc(); i.store(pixels, 0, w * h, 0); }
        else i.init(pixels, palette, bytes(format));
        return i;
    }
    private void init(byte[] image, byte[] palette, int c) {
        int n = Math.min(256, palette.length / c);
        byte[] p = new byte[w * h];
        System.arraycopy(image, 0, p, 0, w * h);
        int[] t = new int[n];
        M3g.toARGB(palette, 0, format, n, t, 0);
        px = p;
        pal = t;
    }
    static int bytes(int format) { return format == ALPHA || format == LUMINANCE ? 1 : format == LUMINANCE_ALPHA ? 2 : format == RGB ? 3 : 4; }
    private void alloc() {
        if (format == RGB) px = new short[w * h];
        else if (format == ALPHA || format == LUMINANCE) {
            px = new byte[w * h];
            byte[] ramp = new byte[256];
            for (int i = 0; i < 256; i++) ramp[i] = (byte) i;
            pal = new int[256];
            M3g.toARGB(ramp, 0, format, 256, pal, 0);
        }
        else px = new int[w * h];
    }
    private void store(byte[] src, int off, int n, int at) {
        if (px instanceof short[]) M3g.to565(src, off, format, n, (short[]) px, at);
        else if (px instanceof byte[]) System.arraycopy(src, off, px, at, n);
        else M3g.toARGB(src, off, format, n, (int[]) px, at);
    }
    public void set(int x, int y, int sw, int sh, byte[] image) {
        if (!mutable) throw new IllegalStateException();
        int c = bytes(format);
        if (x < 0 || y < 0 || sw <= 0 || sh <= 0 || x + sw > w || y + sh > h || image.length < sw * sh * c) throw new IllegalArgumentException();
        M3g.finish(false);
        for (int r = 0; r < sh; r++) store(image, r * sw * c, sw, (y + r) * w + x);
        padded = null;
    }
    public boolean isMutable() { return mutable; }
    public int getFormat() { return format; }
    public int getWidth() { return w; }
    public int getHeight() { return h; }

    static int log2(int v) { int n = 0; while (1 << n < v) n++; return n; }
    boolean pow2() { return (w & w - 1) == 0 && (h & h - 1) == 0; }
    Image2D texture() {
        if (pow2()) return this;
        if (padded == null) padded = new Image2D(this, 1 << log2(w), 1 << log2(h));
        return padded;
    }
    /** As a rendering target: pix565 pixels in, and back. */
    byte[] toScreen() { byte[] b = new byte[w * h * 2]; M3g.rgbToScreen(px, b, w * h); return b; }
    void fromScreen(byte[] b) {
        if (px instanceof short[]) M3g.screenTo565(b, (short[]) px, w * h);
        else {
            short[] t = new short[w * h];
            M3g.screenTo565(b, t, w * h);
            int[] d = (int[]) px;
            byte[] one = null;
            int[] rgb = new int[w];
            for (int y = 0; y < h; y++) {
                board.Pix.unpack(b, w, h, false, 0, y, w, 1, rgb, 0, w);
                System.arraycopy(rgb, 0, d, y * w, w);
            }
        }
        padded = null;
    }
    Object3D copy() {
        Image2D i = new Image2D(format, w, h, mutable, 0);
        base(i);
        i.pal = pal;
        if (!mutable) { i.px = px; i.tex = tex; i.fmt = fmt; i.texFlags = texFlags; i.key = key; }
        else {
            int n = w * h;
            i.px = px instanceof byte[] ? (Object) new byte[n] : px instanceof short[] ? (Object) new short[n] : (Object) new int[n];
            System.arraycopy(px, 0, i.px, 0, n);
        }
        return i;
    }
}
