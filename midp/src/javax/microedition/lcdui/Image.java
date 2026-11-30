package javax.microedition.lcdui;

/* MIDP Image. Pixels are stored in the screen's own format (espjvm/j2me/pix565.h), optionally
 * followed by a 4-bit alpha plane, so a sprite copies straight onto the screen buffer. */
public class Image {
    static final int IMG_RGB565 = 2, IMG_ARGB565 = 3;

    /* package-visible: Graphics reads these directly (a field read is much cheaper than a
     * method call in the interpreter, and drawImage is called hundreds of times per frame) */
    final int width, height;
    final byte[] data;
    final boolean alpha;
    private final int format;
    private final boolean mutable;
    private int[] spans;                         // opacity runs of an image with alpha, made when it is first drawn

    /** null = opaque. (Images with an alpha plane are immutable, so this never changes.) */
    int[] spans() {
        if (alpha && spans == null) spans = board.Pix.spans(data, width, height);
        return spans;
    }

    private Image(int format, int w, int h, byte[] data, boolean mutable) {
        this.width = w; this.height = h; this.data = data; this.mutable = mutable;
        this.alpha = format == IMG_ARGB565;
        this.format = format;
    }

    /* ---- factories ---- */

    /** Mutable image, starts opaque white (per MIDP). */
    public static Image createImage(int w, int h) {
        if (w <= 0 || h <= 0) throw new IllegalArgumentException();
        /* a screen-sized mutable image is a game's back buffer: worth fast memory */
        byte[] d = (w * h * 2 >= 64000 && w * h <= Display.screenWidth() * Display.screenHeight())
            ? board.Pix.newScreen(w * h * 2) : new byte[w * h * 2];
        Image img = new Image(IMG_RGB565, w, h, d, true);
        Graphics g = new Graphics(w, h, d);
        g.setColor(0xFFFFFF);                    // MIDP: opaque white
        g.fillRect(0, 0, w, h);
        return img;
    }

    public static Image createImage(Image src) {
        byte[] d = new byte[src.data.length];
        System.arraycopy(src.data, 0, d, 0, d.length);
        return new Image(src.format, src.width, src.height, d, false);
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
        Graphics g = new Graphics(w, h, d);
        g.setColor(0xFF00FF);
        g.fillRect(0, 0, w, h);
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

    /* ---- instance ---- */
    public Graphics getGraphics() {
        if (!mutable) throw new IllegalStateException("immutable image");
        return new Graphics(width, height, data);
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
        board.Pix.unpack(data, width, height, alpha, x, y, w, h, rgbData, offset, scanlength);
    }

    boolean hasAlpha() { return alpha; }

    /** For lcdui.game.Sprite (not part of MIDP): do two painted image regions (position and size in the image, transform)
     *  have an opaque pixel in common within the w x h area that starts at (ax, ay) / (bx, by) of the painted regions? */
    public static boolean overlap(Image a, int asx, int asy, int asw, int ash, int axf, int ax, int ay,
                                  Image b, int bsx, int bsy, int bsw, int bsh, int bxf, int bx, int by, int w, int h) {
        if (!a.alpha && !b.alpha) return true;
        return board.Pix.overlap(a.data, b.data, new int[] {
            a.width, a.height, a.alpha ? 1 : 0, asx, asy, asw, ash, axf, ax, ay,
            b.width, b.height, b.alpha ? 1 : 0, bsx, bsy, bsw, bsh, bxf, bx, by, w, h });
    }

    /** MIDP 2.0: new immutable image from a (transformed) region. */
    public static Image createImage(Image src, int x, int y, int w, int h, int transform) {
        if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > src.width || y + h > src.height || (transform & ~7) != 0)
            throw new IllegalArgumentException("region outside the image");
        int n = w * h;
        byte[] d = new byte[n * 2 + (src.alpha ? (n + 1) >> 1 : 0)];
        board.Pix.transform(src.data, src.width, src.height, src.alpha, x, y, w, h, transform, d);
        return transform >= 4 ? new Image(src.format, h, w, d, false) : new Image(src.format, w, h, d, false);
    }
}
