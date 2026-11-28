package javax.microedition.lcdui;

import java.io.FileInputStream;

/* MIDP Font backed by bitmap fonts in /fonts/*.fnt on the flash FAT (generated from DejaVu Sans
 * by tools/make_fonts.py: ASCII, Latin-1, Cyrillic; s/m/l sizes, plain + bold). Glyphs are drawn
 * natively by flint.drawing (Graphics.drawString); the metrics below are read from the same
 * file, so layout matches what is drawn. If a font file is missing, metrics fall back to fixed
 * values and text is simply not drawn. */
public final class Font {
    public static final int FACE_SYSTEM = 0, FACE_MONOSPACE = 32, FACE_PROPORTIONAL = 64;
    public static final int STYLE_PLAIN = 0, STYLE_BOLD = 1, STYLE_ITALIC = 2, STYLE_UNDERLINED = 4;
    public static final int SIZE_SMALL = 8, SIZE_MEDIUM = 0, SIZE_LARGE = 16;
    public static final int FONT_STATIC_TEXT = 0, FONT_INPUT_TEXT = 1;

    /* ---- one loaded .fnt file ---- */
    static final class Face {
        final flint.drawing.Font nativeFont;    // null if the file is missing
        final int line, baseline, stdW;
        private final byte[] data;
        private final byte[] widths = new byte[0x530];   // direct table for U+0000..U+052F (0 = absent)
        private final int count;

        Face(String path, int fallbackLine) {
            byte[] d = null;
            try {
                FileInputStream in = new FileInputStream(path);
                d = in.readAllBytes();
                in.close();
            } catch (Exception e) { d = null; }
            flint.drawing.Font nf = null;
            int ln = fallbackLine, n = 0;
            if (d != null && d.length > 8) {
                try { nf = new flint.drawing.Font(new java.io.ByteArrayInputStream(d)); } catch (Exception e) { nf = null; }
                int h = u32(d, 0);
                n = h & 0xFFFF;
                ln = (h >>> 24) & 0xFF;
                for (int i = 0; i < n; i++) {
                    int o = u32(d, 4 + 4 * i);
                    int cp = u32(d, o);
                    if (cp < widths.length) widths[cp] = d[o + 4];
                }
            }
            data = d; count = n; nativeFont = nf; line = ln;
            int a = width('a');
            stdW = a > 0 ? a : ln / 2;
            /* baseline = bottom of 'H' */
            int bl = ln - ln / 5;
            int o = find('H');
            if (o >= 0) bl = d[o + 6] + (d[o + 5] & 0xFF);
            baseline = bl;
        }

        private static int u32(byte[] d, int o) {
            return (d[o] & 0xFF) | ((d[o + 1] & 0xFF) << 8) | ((d[o + 2] & 0xFF) << 16) | ((d[o + 3] & 0xFF) << 24);
        }

        private int find(int cp) {
            if (data == null) return -1;
            int l = 0, r = count - 1;
            while (l <= r) {
                int m = (l + r) >>> 1;
                int o = u32(data, 4 + 4 * m);
                int c = u32(data, o);
                if (c == cp) return o;
                if (c < cp) l = m + 1; else r = m - 1;
            }
            return -1;
        }

        /** glyph width without the 1 px gap, or 0 if the glyph is absent */
        int width(int cp) {
            if (cp < widths.length) return widths[cp] & 0xFF;
            int o = find(cp);
            return o < 0 ? 0 : data[o + 4] & 0xFF;
        }

        /** horizontal advance exactly as the native renderer moves the pen */
        int advance(char c) {
            int w = width(c);
            return (w > 0 || c == ' ') ? w + 1 : stdW + 1;
        }
    }

    private static final Face[] FACES = new Face[6];

    private static Face face(int size, boolean bold) {
        int i = (size == SIZE_SMALL ? 0 : size == SIZE_LARGE ? 2 : 1) * 2 + (bold ? 1 : 0);
        synchronized (FACES) {
            if (FACES[i] == null) {
                String key = (size == SIZE_SMALL ? "s" : size == SIZE_LARGE ? "l" : "m") + (bold ? "b" : "");
                FACES[i] = new Face("/fonts/" + key + ".fnt", size == SIZE_SMALL ? 14 : size == SIZE_LARGE ? 19 : 17);
            }
            return FACES[i];
        }
    }

    private final int face, style, size;
    private Face f;

    private static Font DEFAULT;

    private Font(int face, int style, int size) {
        this.face = face; this.style = style; this.size = size;
    }

    Face glyphs() {
        if (f == null) f = face(size, (style & STYLE_BOLD) != 0);
        return f;
    }

    public static Font getDefaultFont() {
        if (DEFAULT == null) DEFAULT = new Font(FACE_SYSTEM, STYLE_PLAIN, SIZE_MEDIUM);
        return DEFAULT;
    }
    public static Font getFont(int fontSpecifier) { return getDefaultFont(); }
    public static Font getFont(int face, int style, int size) { return new Font(face, style, size); }

    public int getFace() { return face; }
    public int getStyle() { return style; }
    public int getSize() { return size; }
    public boolean isPlain() { return style == STYLE_PLAIN; }
    public boolean isBold() { return (style & STYLE_BOLD) != 0; }
    public boolean isItalic() { return (style & STYLE_ITALIC) != 0; }
    public boolean isUnderlined() { return (style & STYLE_UNDERLINED) != 0; }

    public int getHeight() { return glyphs().line; }
    public int getBaselinePosition() { return glyphs().baseline; }
    public int charWidth(char c) { return glyphs().advance(c); }
    public int charsWidth(char[] ch, int off, int len) {
        Face g = glyphs();
        int w = 0;
        for (int i = 0; i < len; i++) w += g.advance(ch[off + i]);
        return w;
    }
    public int stringWidth(String s) { return s == null ? 0 : substringWidth(s, 0, s.length()); }
    public int substringWidth(String s, int off, int len) {
        Face g = glyphs();
        int w = 0;
        for (int i = 0; i < len; i++) w += g.advance(s.charAt(off + i));
        return w;
    }
}
