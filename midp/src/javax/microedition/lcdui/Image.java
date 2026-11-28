package javax.microedition.lcdui;

import flint.drawing.RawImage;

/* MIDP Image backed by a flint.drawing.RawImage so it can be blitted with Flint's native
 * drawImage. Pixels are stored in Flint's BGR-packed big-endian RGB565 (same encoding as
 * the screen framebuffer / ColorRgb565), so a sprite copies straight onto the panel. */
public class Image {
    static final int IMG_RGB565 = 2, IMG_ARGB565 = 3;

    private final RawImage raw;
    /* package-visible: Graphics reads these directly (a field read is much cheaper than a
     * method call in the interpreter, and drawImage is called hundreds of times per frame) */
    final int width, height;
    final byte[] data;
    final boolean alpha;
    private final boolean mutable;

    private Image(int format, int w, int h, byte[] data, boolean mutable) {
        this.width = w; this.height = h; this.data = data; this.mutable = mutable;
        this.alpha = format == IMG_ARGB565;
        this.raw = new RawImage(format, w, h, data);
    }

    RawImage raw() { return raw; }
    byte[] data() { return data; }

    /* ---- factories ---- */

    /** Mutable image, starts opaque white (per MIDP). */
    public static Image createImage(int w, int h) {
        byte[] d = new byte[w * h * 2];
        java.util.Arrays.fill(d, (byte) 0xFF);   // white = 0xFFFF
        return new Image(IMG_RGB565, w, h, d, true);
    }

    public static Image createImage(Image src) {
        byte[] d = new byte[src.data.length];
        System.arraycopy(src.data, 0, d, 0, d.length);
        return new Image(src.raw.format(), src.width, src.height, d, false);
    }

    public static Image createRGBImage(int[] rgb, int w, int h, boolean processAlpha) {
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        try { return createRGBImage0(rgb, w, h, processAlpha); } finally { if (board.Prof.ON) board.Prof.add(board.Prof.CREATE_RGB, __t); }
    }

    private static Image createRGBImage0(int[] rgb, int w, int h, boolean processAlpha) {
        if (rgb == null) throw new NullPointerException();
        if (w <= 0 || h <= 0 || rgb.length < w * h) throw new IllegalArgumentException();
        int n = w * h;
        byte[] d = new byte[n * 2 + (processAlpha ? (n + 1) >> 1 : 0)];
        board.Pix.pack(rgb, 0, w, w, h, d, processAlpha);
        return new Image(processAlpha ? IMG_ARGB565 : IMG_RGB565, w, h, d, false);
    }

    /** drawRGB helper: region of an ARGB array straight to image bytes (no copy in Java). */
    static Image fromRGB(int[] rgb, int off, int scan, int w, int h, boolean alpha) {
        int n = w * h;
        byte[] d = new byte[n * 2 + (alpha ? (n + 1) >> 1 : 0)];
        board.Pix.pack(rgb, off, scan, w, h, d, alpha);
        return new Image(alpha ? IMG_ARGB565 : IMG_RGB565, w, h, d, false);
    }

    /* PNG: decode natively (ROM miniz inflate) into Flint's RGB565/ARGB565 layout. Falls back
     * to a magenta placeholder of the right size if decode fails (unsupported format etc.). */
    public static Image createImage(byte[] imageData, int off, int len) {
        int[] wh = new int[3];
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        byte[] px = board.Png.decode(imageData, off, len, wh);
        if (board.Prof.ON) board.Prof.add(board.Prof.PNG, __t);
        if (px != null)
            return new Image(wh[2], wh[0], wh[1], px, false);

        int w = 16, h = 16;
        if (len >= 24 && (imageData[off] & 0xFF) == 0x89) {   // PNG signature
            w = beInt(imageData, off + 16);                   // IHDR width
            h = beInt(imageData, off + 20);                   // IHDR height
        }
        if (w <= 0 || w > 2048) w = 16;
        if (h <= 0 || h > 2048) h = 16;
        byte[] d = new byte[w * h * 2];
        for (int i = 0; i < w * h; i++) { d[2 * i] = (byte) 0xF8; d[2 * i + 1] = (byte) 0x1F; } // magenta
        return new Image(IMG_RGB565, w, h, d, false);
    }
    public static Image createImage(java.io.InputStream stream) throws java.io.IOException {
        byte[] data = stream.readAllBytes();
        return createImage(data, 0, data.length);
    }
    public static Image createImage(String name) throws java.io.IOException {
        try (java.io.InputStream is = Image.class.getResourceAsStream(name)) {
            if (is == null) throw new java.io.IOException("resource not found: " + name);
            return createImage(is);
        }
    }
    private static int beInt(byte[] b, int o) {
        return ((b[o] & 0xFF) << 24) | ((b[o + 1] & 0xFF) << 16) | ((b[o + 2] & 0xFF) << 8) | (b[o + 3] & 0xFF);
    }

    /* Flint BGR-packed big-endian RGB565 (matches ColorRgb565). */
    static void pack565(byte[] d, int i, int argb) {
        int r = (argb >> 16) & 0xFF, g = (argb >> 8) & 0xFF, b = argb & 0xFF;
        int v = ((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3);   // B high, R low
        d[2 * i]     = (byte) (v >> 8);
        d[2 * i + 1] = (byte) (v & 0xFF);
    }

    /* ---- instance ---- */
    public Graphics getGraphics() {
        if (!mutable) throw new IllegalStateException("immutable image");
        flint.drawing.Graphics fg = flint.drawing.Graphics.create(width, height, data);
        return new Graphics(fg, width, height, data);
    }
    public int getWidth() { return width; }
    public int getHeight() { return height; }
    public boolean isMutable() { return mutable; }

    /** MIDP 2.0: ARGB pixels of a region (alpha from the 4-bit plane, else opaque). */
    public void getRGB(int[] rgbData, int offset, int scanlength, int x, int y, int w, int h) {
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        try { getRGB0(rgbData, offset, scanlength, x, y, w, h); } finally { if (board.Prof.ON) board.Prof.add(board.Prof.GET_RGB, __t); }
    }

    private void getRGB0(int[] rgbData, int offset, int scanlength, int x, int y, int w, int h) {
        if (rgbData == null) throw new NullPointerException();
        if (x < 0 || y < 0 || x + w > width || y + h > height || w < 0 || h < 0)
            throw new IllegalArgumentException("region outside the image");
        if (w == 0 || h == 0) return;
        if (offset < 0 || offset + (h - 1) * scanlength + w > rgbData.length) throw new ArrayIndexOutOfBoundsException();
        board.Pix.unpack(data, width, height, raw.format() == IMG_ARGB565, x, y, w, h, rgbData, offset, scanlength);
    }

    boolean hasAlpha() { return alpha; }

    /* ---- transformed regions for Graphics.drawRegion, cached per (region, transform) ---- */
    private java.util.Hashtable<Long, Image> xfCache;

    Image transformed(int sx, int sy, int sw, int sh, int transform) {
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        try { return transformed0(sx, sy, sw, sh, transform); } finally { if (board.Prof.ON) board.Prof.add(board.Prof.XF_BUILD, __t); }
    }

    private Image transformed0(int sx, int sy, int sw, int sh, int transform) {
        Long key = null;
        if (!mutable) {
            key = Long.valueOf(((long) sx << 39) | ((long) sy << 26) | ((long) sw << 13) | ((long) sh) | ((long) transform << 52));
            if (xfCache == null) xfCache = new java.util.Hashtable<>();
            Image c = xfCache.get(key);
            if (c != null) return c;
        }
        boolean a = hasAlpha();
        boolean swap = transform == 5 || transform == 6 || transform == 7 || transform == 4;  // 90/270 variants
        int dw = swap ? sh : sw, dh = swap ? sw : sh;
        int n = sw * sh;
        byte[] d = new byte[n * 2 + (a ? (n + 1) >> 1 : 0)];
        board.Pix.transform(data, width, height, a, sx, sy, sw, sh, transform, d);
        Image img = new Image(a ? IMG_ARGB565 : IMG_RGB565, dw, dh, d, false);
        if (key != null) {
            if (xfCache.size() > 256) xfCache.clear();
            xfCache.put(key, img);
        }
        return img;
    }
}
