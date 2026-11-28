package javax.microedition.lcdui;

import flint.drawing.Color;

/* MIDP Graphics mapped onto flint.drawing.Graphics (which rasterizes natively into the
 * target RGB565 buffer). Tracks color/font/clip/translate; image ops are added in the
 * lcdui.Image increment. */
public class Graphics {
    /* anchors */
    public static final int HCENTER = 1, VCENTER = 2, LEFT = 4, RIGHT = 8, TOP = 16, BOTTOM = 32, BASELINE = 64;
    /* stroke styles */
    public static final int SOLID = 0, DOTTED = 1;

    private final flint.drawing.Graphics fg;
    private final int bufW, bufH;
    private final byte[] buf;                    // target pixels (screen or mutable image), RGB565 BE BGR
    private int c565;                            // current colour in the buffer's pixel format

    private int color = 0;                       // 0xRRGGBB
    private Color fcolor = new Color(0, 0, 0);
    private Font font = Font.getDefaultFont();
    private int transX = 0, transY = 0;
    private int clipX, clipY, clipW, clipH;
    private int stroke = SOLID;

    Graphics(flint.drawing.Graphics fg, int w, int h, byte[] buf) {
        this.fg = fg; this.bufW = w; this.bufH = h; this.buf = buf;
        this.clipX = 0; this.clipY = 0; this.clipW = w; this.clipH = h;
    }

    /* Reset to a fresh per-frame state (MIDP hands paint() an identity-transform,
     * full-clip Graphics each time). */
    void reset() {
        fg.setTransform(0, 0);
        transX = 0; transY = 0;
        setClip(0, 0, bufW, bufH);
        setColor(0);
        font = Font.getDefaultFont();
    }

    flint.drawing.Graphics flint() { return fg; }

    /* ---- color / font ---- */
    public void setColor(int rgb) {
        rgb &= 0xFFFFFF;
        if (rgb == color && fcolor != null) return;    // games set the same colour constantly
        color = rgb;
        int r = (rgb >> 16) & 0xFF, g = (rgb >> 8) & 0xFF, b = rgb & 0xFF;
        fcolor = new Color(r, g, b);
        c565 = ((b >> 3) << 11) | ((g >> 2) << 5) | (r >> 3);
    }
    public void setColor(int r, int g, int b) { setColor((r << 16) | (g << 8) | b); }
    public int getColor() { return color; }
    public int getRedComponent() { return (color >> 16) & 0xFF; }
    public int getGreenComponent() { return (color >> 8) & 0xFF; }
    public int getBlueComponent() { return color & 0xFF; }
    public int getGrayScale() { return (getRedComponent() + getGreenComponent() + getBlueComponent()) / 3; }
    public void setGrayScale(int v) { setColor(v, v, v); }
    public void setStrokeStyle(int s) { stroke = s; }
    public int getStrokeStyle() { return stroke; }
    public void setFont(Font f) { if (f != null) font = f; }
    public Font getFont() { return font; }

    /* ---- transform / clip ----
     * MIDP clip coords are in the CURRENT (translated) user space, but the native
     * flint.drawing layer applies the translation only to draw ops (x+OX, y+OY) — it treats
     * the clip rectangle as absolute framebuffer coords. To keep the two consistent we store
     * the clip in DEVICE space (clipX/clipY already include the translation) and convert back
     * to user space in the getters. Without this, any clip set while a translation is active
     * landed transX/transY pixels away from the geometry it was meant to bound: harmless for
     * the menus (no translate) but wrong for the in-level renderer, which sets the clip and
     * then translates the camera before drawing — so the level clipped itself away. */
    public void translate(int x, int y) { transX += x; transY += y; fg.translate(x, y); }
    public int getTranslateX() { return transX; }
    public int getTranslateY() { return transY; }

    public void setClip(int x, int y, int w, int h) {
        clipX = x + transX; clipY = y + transY; clipW = w; clipH = h;   // fold translation in -> device space
        fg.setClip(clipX, clipY, w, h);
    }
    public void clipRect(int x, int y, int w, int h) {
        int dx = x + transX, dy = y + transY;                          // incoming rect -> device space
        int nx = Math.max(clipX, dx), ny = Math.max(clipY, dy);
        int nx2 = Math.min(clipX + clipW, dx + w), ny2 = Math.min(clipY + clipH, dy + h);
        clipX = nx; clipY = ny; clipW = Math.max(0, nx2 - nx); clipH = Math.max(0, ny2 - ny);
        fg.setClip(clipX, clipY, clipW, clipH);
    }
    public int getClipX() { return clipX - transX; }                   // device space -> user space
    public int getClipY() { return clipY - transY; }
    public int getClipWidth() { return clipW; }
    public int getClipHeight() { return clipH; }

    /* ---- primitives ---- */
    public void fillRect(int x, int y, int w, int h) { long __t = board.Prof.ON ? board.Prof.t() : 0; try { fg.fillRect(fcolor, x, y, w, h); } finally { if (board.Prof.ON) board.Prof.add(board.Prof.FILL_RECT, __t); } }
    public void drawRect(int x, int y, int w, int h) { fg.drawRect(fcolor, 1, x, y, w, h); }
    public void drawLine(int x1, int y1, int x2, int y2) { long __t = board.Prof.ON ? board.Prof.t() : 0; try { fg.drawLine(fcolor, 1, x1, y1, x2, y2); } finally { if (board.Prof.ON) board.Prof.add(board.Prof.DRAW_LINE, __t); } }
    public void fillRoundRect(int x, int y, int w, int h, int aw, int ah) { fg.fillRoundRect(fcolor, x, y, w, h, aw, aw, aw, aw); }
    public void drawRoundRect(int x, int y, int w, int h, int aw, int ah) { fg.drawRoundRect(fcolor, 1, x, y, w, h, aw, aw, aw, aw); }
    public void fillArc(int x, int y, int w, int h, int sa, int aa) { fg.fillEllipse(fcolor, x, y, w, h); }
    public void drawArc(int x, int y, int w, int h, int sa, int aa) { fg.drawEllipse(fcolor, 1, x, y, w, h); }

    public void fillTriangle(int x1, int y1, int x2, int y2, int x3, int y3) {
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        board.Pix.fillTri(buf, bufW, bufH, clipX, clipY, clipW, clipH,
                          x1 + transX, y1 + transY, x2 + transX, y2 + transY, x3 + transX, y3 + transY, c565);
        if (board.Prof.ON) board.Prof.add(board.Prof.FILL_POLY, __t);
    }

    /** Scanline polygon fill (even-odd), sampled at pixel centres; also used by Nokia
     *  DirectGraphics.fillPolygon. Not MIDP API. */
    public static void __fillPolygon(Graphics g, int[] xs, int xo, int[] ys, int yo, int n) {
        if (n < 3) return;
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        board.Pix.fillPoly(g.buf, g.bufW, g.bufH, g.clipX, g.clipY, g.clipW, g.clipH, g.transX, g.transY,
                           xs, xo, ys, yo, n, g.c565);
        if (board.Prof.ON) board.Prof.add(board.Prof.FILL_POLY, __t);
    }

    /* ---- text: bitmap fonts from /fonts (see Font), rasterized natively ---- */
    public void drawString(String s, int x, int y, int anchor) {
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        try {
        if (s == null) throw new NullPointerException();
        if (s.length() == 0) return;
        Font.Face g = font.glyphs();
        if (g.nativeFont == null) return;
        int w = font.stringWidth(s);
        if ((anchor & HCENTER) != 0) x -= w / 2;
        else if ((anchor & RIGHT) != 0) x -= w;
        if ((anchor & BASELINE) != 0) y -= g.baseline;
        else if ((anchor & BOTTOM) != 0) y -= g.line;
        else if ((anchor & VCENTER) != 0) y -= g.line / 2;     // not MIDP for text, but harmless
        fg.drawString(s, g.nativeFont, fcolor, x, y);
        if (font.isUnderlined()) fg.fillRect(fcolor, x, y + g.baseline + 1, w, 1);
        } finally { if (board.Prof.ON) board.Prof.add(board.Prof.DRAW_STRING, __t); }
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
    private void blit(Image img, int sx, int sy, int sw, int sh, int dx, int dy) {
        board.Pix.blit(buf, bufW, bufH, clipX, clipY, clipW, clipH,
                       img.data, img.width, img.height, img.alpha,
                       sx, sy, sw, sh, dx + transX, dy + transY);
    }

    public void drawImage(Image img, int x, int y, int anchor) {
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        int w = img.width, h = img.height;                 // NPE on null img, as MIDP requires
        if (anchor != (LEFT | TOP) && anchor != 0) { x = anchorX(x, w, anchor); y = anchorY(y, h, anchor); }
        board.Pix.blit(buf, bufW, bufH, clipX, clipY, clipW, clipH,
                       img.data, w, h, img.alpha, 0, 0, w, h, x + transX, y + transY);
        if (board.Prof.ON) board.Prof.add(board.Prof.DRAW_IMAGE, __t);
    }

    /* Sub-rectangle blit. The 7 MIDP transforms (mirror / rotate) blit a transformed copy that is
     * built natively once and cached on the source image. */
    public void drawRegion(Image src, int sx, int sy, int sw, int sh,
                           int transform, int dx, int dy, int anchor) {
        if (src == null) throw new NullPointerException();
        if (sw <= 0 || sh <= 0) return;
        if (sx < 0 || sy < 0 || sx + sw > src.getWidth() || sy + sh > src.getHeight())
            throw new IllegalArgumentException("region outside the image");
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        if (transform >= 1 && transform <= 7) {
            Image t = src.transformed(sx, sy, sw, sh, transform);
            int w = t.getWidth(), h = t.getHeight();
            blit(t, 0, 0, w, h, anchorX(dx, w, anchor), anchorY(dy, h, anchor));
            if (board.Prof.ON) board.Prof.add(board.Prof.REGION_XF, __t);
            return;
        }
        blit(src, sx, sy, sw, sh, anchorX(dx, sw, anchor), anchorY(dy, sh, anchor));
        if (board.Prof.ON) board.Prof.add(board.Prof.DRAW_REGION, __t);
    }

    /** MIDP 2.0 drawRGB: ARGB pixel array, optionally alpha-blended. */
    public void drawRGB(int[] rgbData, int offset, int scanlength, int x, int y, int width, int height,
                        boolean processAlpha) {
        if (rgbData == null) throw new NullPointerException();
        if (width <= 0 || height <= 0) return;
        if (offset < 0 || offset + (height - 1) * scanlength + width > rgbData.length) throw new ArrayIndexOutOfBoundsException();
        long __t = board.Prof.ON ? board.Prof.t() : 0;
        Image img = Image.fromRGB(rgbData, offset, scanlength, width, height, processAlpha);
        blit(img, 0, 0, width, height, x, y);
        if (board.Prof.ON) board.Prof.add(board.Prof.DRAW_RGB, __t);
    }

    private int anchorX(int x, int w, int anchor) {
        if ((anchor & RIGHT) != 0) return x - w;
        if ((anchor & HCENTER) != 0) return x - w / 2;
        return x;   // LEFT / default
    }
    private int anchorY(int y, int h, int anchor) {
        if ((anchor & BOTTOM) != 0) return y - h;
        if ((anchor & VCENTER) != 0) return y - h / 2;
        return y;   // TOP / BASELINE / default
    }
}
