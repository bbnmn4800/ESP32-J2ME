package javax.microedition.lcdui;

import board.Pix;
import board.Prof;

/* MIDP Graphics. All state the natives need is in one int array (st), so a drawing call is a single
 * native call with the buffer, the state and the coordinates (board.Pix, flint_native_pix.cpp). */
public class Graphics {
    /* anchors */
    public static final int HCENTER = 1, VCENTER = 2, LEFT = 4, RIGHT = 8, TOP = 16, BOTTOM = 32, BASELINE = 64;
    /* stroke styles */
    public static final int SOLID = 0, DOTTED = 1;

    /* st[] layout, shared with flint_native_pix.cpp */
    private static final int W = 0, H = 1, CX = 2, CY = 3, CW = 4, CH = 5, TX = 6, TY = 7, COLOR = 8, DOT = 9;

    private final byte[] buf;               // target pixels (screen or mutable image), RGB565 BE BGR
    private final int[] st = new int[10];
    private Font font = Font.getDefaultFont();

    Graphics(int w, int h, byte[] buf) {
        this.buf = buf;
        st[W] = w; st[H] = h;
        st[CW] = w; st[CH] = h;
    }

    /** For javax.microedition.m3g: the target's pixels and state. */
    public byte[] __pixels() { return buf; }
    public int[] __state() { return st; }

    /* Reset to a fresh per-frame state (MIDP hands paint() an identity-transform,
     * full-clip Graphics each time). */
    void reset() {
        int[] s = st;
        s[TX] = 0; s[TY] = 0;
        s[CX] = 0; s[CY] = 0; s[CW] = s[W]; s[CH] = s[H];
        s[DOT] = 0;
        setColor(0);
        font = Font.getDefaultFont();
    }

    /* ---- color / font ---- */
    public void setColor(int rgb) {
        st[COLOR] = rgb & 0xFFFFFF;
    }
    public void setColor(int r, int g, int b) {
        if (((r | g | b) & ~0xFF) != 0) throw new IllegalArgumentException();
        setColor((r << 16) | (g << 8) | b);
    }
    public int getColor() { return st[COLOR]; }
    public int getRedComponent() { return (st[COLOR] >> 16) & 0xFF; }
    public int getGreenComponent() { return (st[COLOR] >> 8) & 0xFF; }
    public int getBlueComponent() { return st[COLOR] & 0xFF; }
    public int getGrayScale() { return (getRedComponent() + getGreenComponent() + getBlueComponent()) / 3; }
    public void setGrayScale(int v) { setColor(v, v, v); }
    public int getDisplayColor(int rgb) { return rgb & 0xF8FCF8; }
    public void setStrokeStyle(int s) {
        if (s != SOLID && s != DOTTED) throw new IllegalArgumentException();
        st[DOT] = s;
    }
    public int getStrokeStyle() { return st[DOT]; }
    public void setFont(Font f) { font = (f != null) ? f : Font.getDefaultFont(); }
    public Font getFont() { return font; }

    /* ---- transform / clip ----
     * MIDP clip coordinates are in the current (translated) user space; the clip is stored in device
     * space and converted back by the getters. */
    public void translate(int x, int y) { st[TX] += x; st[TY] += y; }
    public int getTranslateX() { return st[TX]; }
    public int getTranslateY() { return st[TY]; }

    public void setClip(int x, int y, int w, int h) {
        int[] s = st;
        s[CX] = x + s[TX]; s[CY] = y + s[TY];
        s[CW] = w > 0 ? w : 0; s[CH] = h > 0 ? h : 0;
    }
    public void clipRect(int x, int y, int w, int h) {
        int[] s = st;
        int dx = x + s[TX], dy = y + s[TY];
        int x2 = dx + w, y2 = dy + h;
        int cx = s[CX], cy = s[CY], cx2 = cx + s[CW], cy2 = cy + s[CH];
        if (dx > cx) cx = dx;
        if (dy > cy) cy = dy;
        if (x2 < cx2) cx2 = x2;
        if (y2 < cy2) cy2 = y2;
        s[CX] = cx; s[CY] = cy;
        s[CW] = cx2 > cx ? cx2 - cx : 0;
        s[CH] = cy2 > cy ? cy2 - cy : 0;
    }
    public int getClipX() { return st[CX] - st[TX]; }
    public int getClipY() { return st[CY] - st[TY]; }
    public int getClipWidth() { return st[CW]; }
    public int getClipHeight() { return st[CH]; }

    /* ---- primitives ---- */
    public void fillRect(int x, int y, int w, int h) {
        if (Prof.ON) { long t = Prof.t(); Pix.fillRect(buf, st, x, y, w, h); Prof.add(Prof.FILL_RECT, t); return; }
        Pix.fillRect(buf, st, x, y, w, h);
    }
    public void drawLine(int x1, int y1, int x2, int y2) {
        if (Prof.ON) { long t = Prof.t(); Pix.drawLine(buf, st, x1, y1, x2, y2); Prof.add(Prof.DRAW_LINE, t); return; }
        Pix.drawLine(buf, st, x1, y1, x2, y2);
    }
    public void drawRect(int x, int y, int w, int h) { Pix.drawRect(buf, st, x, y, w, h); }
    public void fillRoundRect(int x, int y, int w, int h, int aw, int ah) { Pix.roundRect(buf, st, x, y, w, h, aw, ah, true); }
    public void drawRoundRect(int x, int y, int w, int h, int aw, int ah) { Pix.roundRect(buf, st, x, y, w, h, aw, ah, false); }
    public void fillArc(int x, int y, int w, int h, int startAngle, int arcAngle) { Pix.fillArc(buf, st, x, y, w, h, startAngle, arcAngle); }
    public void drawArc(int x, int y, int w, int h, int startAngle, int arcAngle) { Pix.drawArc(buf, st, x, y, w, h, startAngle, arcAngle); }

    public void fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3) {
        if (Prof.ON) { long t = Prof.t(); Pix.fillTri(buf, st, x1, y1, x2, y2, x3, y3); Prof.add(Prof.FILL_POLY, t); return; }
        Pix.fillTri(buf, st, x1, y1, x2, y2, x3, y3);
    }

    /** Scanline polygon fill (even-odd), sampled at pixel centres; used by Nokia
     *  DirectGraphics.fillPolygon. Not MIDP API. */
    public static void __fillPolygon(Graphics g, int[] xs, int xo, int[] ys, int yo, int n) {
        if (n < 3) return;
        if (Prof.ON) { long t = Prof.t(); Pix.fillPoly(g.buf, g.st, xs, xo, ys, yo, n); Prof.add(Prof.FILL_POLY, t); return; }
        Pix.fillPoly(g.buf, g.st, xs, xo, ys, yo, n);
    }

    /* ---- text: bitmap fonts from /fonts (see Font), rasterized natively ---- */
    public void drawString(String s, int x, int y, int anchor) {
        long t = Prof.ON ? Prof.t() : 0;
        if (s == null) throw new NullPointerException();
        Font.Face g = font.glyphs();
        if (g.data == null || s.length() == 0) return;
        if ((anchor & (HCENTER | RIGHT)) != 0 || font.isUnderlined()) {
            int w = font.stringWidth(s);
            if ((anchor & HCENTER) != 0) x -= w / 2;
            else if ((anchor & RIGHT) != 0) x -= w;
        }
        if ((anchor & BASELINE) != 0) y -= g.baseline;
        else if ((anchor & BOTTOM) != 0) y -= g.line;
        else if ((anchor & VCENTER) != 0) y -= g.line / 2;     // not MIDP for text, but harmless
        Pix.drawText(buf, st, g.data, s, x, y);
        if (font.isUnderlined()) Pix.fillRect(buf, st, x, y + g.baseline + 1, font.stringWidth(s), 1);
        if (Prof.ON) Prof.add(Prof.DRAW_STRING, t);
    }
    public void drawSubstring(String s, int off, int len, int x, int y, int anchor) {
        if (off < 0 || len < 0 || off + len > s.length()) throw new StringIndexOutOfBoundsException();
        drawString(s.substring(off, off + len), x, y, anchor);
    }
    public void drawChar(char c, int x, int y, int anchor) { drawString(String.valueOf(c), x, y, anchor); }
    public void drawChars(char[] data, int off, int len, int x, int y, int anchor) {
        drawString(new String(data, off, len), x, y, anchor);
    }

    /* ---- images: native clipped blits straight into the target buffer ---- */
    public void drawImage(Image img, int x, int y, int anchor) {
        int w = img.width, h = img.height;                 // NPE on null img, as MIDP requires
        if (Prof.ON) { long t = Prof.t(); Pix.drawRegion(buf, st, img.data, img.spans(), w, h, 0, 0, w, h, 0, x, y, anchor); Prof.add(Prof.DRAW_IMAGE, t); return; }
        Pix.drawRegion(buf, st, img.data, img.spans(), w, h, 0, 0, w, h, 0, x, y, anchor);
    }

    /** Sub-rectangle with one of the 8 MIDP transforms (mirror / rotate). */
    public void drawRegion(Image src, int sx, int sy, int sw, int sh,
                           int transform, int dx, int dy, int anchor) {
        int w = src.width, h = src.height;
        if (sx < 0 || sy < 0 || sx + sw > w || sy + sh > h || (transform & ~7) != 0)
            throw new IllegalArgumentException("region outside the image");
        if (Prof.ON) {
            long t = Prof.t();
            Pix.drawRegion(buf, st, src.data, src.spans(), w, h, sx, sy, sw, sh, transform, dx, dy, anchor);
            Prof.add(transform == 0 ? Prof.DRAW_REGION : Prof.REGION_XF, t);
            return;
        }
        Pix.drawRegion(buf, st, src.data, src.spans(), w, h, sx, sy, sw, sh, transform, dx, dy, anchor);
    }

    /** For com.nokia.mid.ui: 16-bit pixels straight into the target. */
    public static void __drawShorts(Graphics g, short[] px, int off, int scan, int x, int y, int w, int h, int format, boolean alpha) {
        if (w < 0 || h < 0) throw new IllegalArgumentException();
        if (w == 0 || h == 0) return;
        int last = off + (h - 1) * scan;
        if (Math.min(off, last) < 0 || Math.max(off, last) + w > px.length) throw new ArrayIndexOutOfBoundsException();
        Pix.drawShorts(g.buf, g.st, px, off, scan, x, y, w, h, format, alpha);
    }

    /** For com.nokia.mid.ui: opaque ARGB pixels of the target (black outside of it). */
    public static int[] __getPixels(Graphics g, int x, int y, int w, int h) {
        if (w < 0 || h < 0) throw new IllegalArgumentException();
        int[] px = new int[w * h];
        x += g.st[TX]; y += g.st[TY];
        int x0 = Math.max(x, 0), y0 = Math.max(y, 0), x1 = Math.min(x + w, g.st[W]), y1 = Math.min(y + h, g.st[H]);
        if (x0 < x1 && y0 < y1) Pix.unpack(g.buf, g.st[W], g.st[H], false, x0, y0, x1 - x0, y1 - y0, px, (y0 - y) * w + x0 - x, w);
        for (int i = 0; i < px.length; i++) px[i] |= 0xFF000000;
        return px;
    }

    /** MIDP 2.0 drawRGB: ARGB pixel array, optionally alpha-blended. */
    public void drawRGB(int[] rgbData, int offset, int scanlength, int x, int y, int width, int height,
                        boolean processAlpha) {
        if (rgbData == null) throw new NullPointerException();
        if (width <= 0 || height <= 0) return;
        int last = offset + (height - 1) * scanlength;
        if (offset < 0 || last < 0 || offset + width > rgbData.length || last + width > rgbData.length) throw new ArrayIndexOutOfBoundsException();
        if (Prof.ON) { long t = Prof.t(); Pix.drawRGB(buf, st, rgbData, offset, scanlength, x, y, width, height, processAlpha); Prof.add(Prof.DRAW_RGB, t); return; }
        Pix.drawRGB(buf, st, rgbData, offset, scanlength, x, y, width, height, processAlpha);
    }

    /** MIDP 2.0 copyArea: part of this (mutable image) target onto itself. */
    public void copyArea(int xSrc, int ySrc, int w, int h, int xDest, int yDest, int anchor) {
        if (w <= 0 || h <= 0) return;
        int bw = st[W], bh = st[H], sx = xSrc + st[TX], sy = ySrc + st[TY];
        if (sx < 0 || sy < 0 || sx + w > bw || sy + h > bh) throw new IllegalArgumentException();
        byte[] tmp = new byte[w * h * 2];
        for (int r = 0; r < h; r++) System.arraycopy(buf, 2 * ((sy + r) * bw + sx), tmp, 2 * r * w, 2 * w);
        Pix.drawRegion(buf, st, tmp, null, w, h, 0, 0, w, h, 0, xDest, yDest, anchor);
    }
}
