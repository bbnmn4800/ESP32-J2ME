package com.nokia.mid.ui;

import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;

/* DirectGraphics over a MIDP Graphics. Nokia's flip/rotate "manipulation" (flip first, then
 * rotate counter-clockwise) maps onto the eight MIDP Sprite transforms used by drawRegion. */
final class DirectGraphicsImpl implements DirectGraphics {
    /* index: (flipH ? 8 : 0) + (flipV ? 4 : 0) + rotation/90  -> MIDP transform
     * (computed by composing the pixel mappings, see tools notes in Graphics.drawRegion) */
    private static final int[] XF = { 0, 6, 3, 5, 1, 7, 2, 4, 2, 4, 1, 7, 3, 5, 0, 6 };

    private final Graphics g;
    private int alpha = 0xFF;

    DirectGraphicsImpl(Graphics g) { this.g = g; }

    static int midpTransform(int manipulation) {
        int rot = manipulation & 0x1FF;
        int r = rot == ROTATE_90 ? 1 : rot == ROTATE_180 ? 2 : rot == ROTATE_270 ? 3 : 0;
        int i = ((manipulation & FLIP_HORIZONTAL) != 0 ? 8 : 0) + ((manipulation & FLIP_VERTICAL) != 0 ? 4 : 0) + r;
        return XF[i];
    }

    private void color(int argb) { alpha = (argb >>> 24) & 0xFF; g.setColor(argb & 0xFFFFFF); }

    public void setARGBColor(int argb) { color(argb); }
    public int getAlphaComponent() { return alpha; }
    public int getNativePixelFormat() { return TYPE_USHORT_565_RGB; }

    public void drawImage(Image img, int x, int y, int anchor, int manipulation) {
        if (img == null) throw new NullPointerException();
        int t = midpTransform(manipulation);
        if (t == 0) g.drawImage(img, x, y, anchor);
        else g.drawRegion(img, 0, 0, img.getWidth(), img.getHeight(), t, x, y, anchor);
    }

    public void drawTriangle(int x1, int y1, int x2, int y2, int x3, int y3, int argb) {
        color(argb);
        g.drawLine(x1, y1, x2, y2); g.drawLine(x2, y2, x3, y3); g.drawLine(x3, y3, x1, y1);
    }

    public void fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3, int argb) {
        color(argb);
        g.fillTriangle(x1, y1, x2, y2, x3, y3);
    }

    public void drawPolygon(int[] xs, int xo, int[] ys, int yo, int n, int argb) {
        color(argb);
        for (int i = 0; i < n; i++) {
            int j = (i + 1) % n;
            g.drawLine(xs[xo + i], ys[yo + i], xs[xo + j], ys[yo + j]);
        }
    }

    public void fillPolygon(int[] xs, int xo, int[] ys, int yo, int n, int argb) {
        color(argb);
        Graphics.__fillPolygon(g, xs, xo, ys, yo, n);
    }

    /* ---- raw pixels: ARGB 8888 / 4444 / 565 supported; others ignored ---- */
    public void drawPixels(int[] pixels, boolean transparency, int offset, int scanlength, int x, int y,
                           int width, int height, int manipulation, int format) {
        if (pixels == null) throw new NullPointerException();
        boolean a = transparency && format == TYPE_INT_8888_ARGB;
        if (manipulation == 0) { g.drawRGB(pixels, offset, scanlength, x, y, width, height, a); return; }
        int[] px = new int[width * height];
        for (int r = 0; r < height; r++) System.arraycopy(pixels, offset + r * scanlength, px, r * width, width);
        blit(px, width, height, a, x, y, manipulation);
    }

    public void drawPixels(short[] pixels, boolean transparency, int offset, int scanlength, int x, int y,
                           int width, int height, int manipulation, int format) {
        if (pixels == null) throw new NullPointerException();
        if (manipulation == 0) {
            Graphics.__drawShorts(g, pixels, offset, scanlength, x, y, width, height, format, transparency);
            return;
        }
        int[] px = new int[width * height];
        for (int r = 0; r < height; r++)
            for (int c = 0; c < width; c++) {
                int p = pixels[offset + r * scanlength + c] & 0xFFFF;
                int argb;
                if (format == TYPE_USHORT_4444_ARGB) {
                    argb = (((p >> 12) & 15) * 17 << 24) | (((p >> 8) & 15) * 17 << 16) | (((p >> 4) & 15) * 17 << 8) | ((p & 15) * 17);
                    if (!transparency) argb |= 0xFF000000;
                } else if (format == TYPE_USHORT_1555_ARGB || format == TYPE_USHORT_555_RGB) {
                    argb = ((p & 0x8000) != 0 || !transparency || format == TYPE_USHORT_555_RGB ? 0xFF000000 : 0) | (((p >> 10) & 31) << 19) | (((p >> 5) & 31) << 11) | ((p & 31) << 3);
                } else if (format == TYPE_USHORT_444_RGB) {
                    argb = 0xFF000000 | (((p >> 8) & 15) * 17 << 16) | (((p >> 4) & 15) * 17 << 8) | ((p & 15) * 17);
                } else { // 565
                    argb = 0xFF000000 | (((p >> 11) & 31) << 19) | (((p >> 5) & 63) << 10) | ((p & 31) << 3);
                }
                px[r * width + c] = argb;
            }
        blit(px, width, height, transparency, x, y, manipulation);
    }

    public void drawPixels(byte[] pixels, byte[] mask, int offset, int scanlength, int x, int y,
                           int width, int height, int manipulation, int format) {
        /* 1/2/4/8-bit grey and 332 formats: rarely used by games; not implemented */
    }

    private void blit(int[] px, int w, int h, boolean alpha, int x, int y, int manipulation) {
        if (manipulation == 0) { g.drawRGB(px, 0, w, x, y, w, h, alpha); return; }
        Image img = Image.createRGBImage(px, w, h, alpha);
        drawImage(img, x, y, Graphics.LEFT | Graphics.TOP, manipulation);
    }

    public void getPixels(int[] pixels, int offset, int scanlength, int x, int y, int width, int height, int format) {
        if (pixels == null) throw new NullPointerException();
        if (format != TYPE_INT_888_RGB && format != TYPE_INT_8888_ARGB) throw new IllegalArgumentException();
        int[] px = Graphics.__getPixels(g, x, y, width, height);
        for (int r = 0; r < height; r++)
            for (int c = 0; c < width; c++) {
                int p = px[r * width + c];
                pixels[offset + r * scanlength + c] = format == TYPE_INT_888_RGB ? p & 0xFFFFFF : p;
            }
    }
    public void getPixels(short[] pixels, int offset, int scanlength, int x, int y, int width, int height, int format) {
        if (pixels == null) throw new NullPointerException();
        int[] px = Graphics.__getPixels(g, x, y, width, height);
        for (int r = 0; r < height; r++)
            for (int c = 0; c < width; c++) {
                int p = px[r * width + c], v;
                if (format == TYPE_USHORT_4444_ARGB || format == TYPE_USHORT_444_RGB)
                    v = (format == TYPE_USHORT_4444_ARGB ? 0xF000 : 0) | (p >> 12 & 0xF00) | (p >> 8 & 0xF0) | (p >> 4 & 0xF);
                else if (format == TYPE_USHORT_1555_ARGB || format == TYPE_USHORT_555_RGB)
                    v = (format == TYPE_USHORT_1555_ARGB ? 0x8000 : 0) | (p >> 9 & 0x7C00) | (p >> 6 & 0x3E0) | (p >> 3 & 0x1F);
                else v = (p >> 8 & 0xF800) | (p >> 5 & 0x7E0) | (p >> 3 & 0x1F);
                pixels[offset + r * scanlength + c] = (short) v;
            }
    }
    public void getPixels(byte[] pixels, byte[] mask, int offset, int scanlength, int x, int y, int width, int height, int format) {}
}
