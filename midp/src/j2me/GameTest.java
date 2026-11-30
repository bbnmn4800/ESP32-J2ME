package j2me;

import java.util.Random;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;
import javax.microedition.lcdui.game.LayerManager;
import javax.microedition.lcdui.game.Sprite;
import javax.microedition.lcdui.game.TiledLayer;

/** Self test of lcdui.game (console: !run /lib/midp.jar j2me/GameTest): positions and collisions against what is
 *  really painted. */
public class GameTest {
    static int bad, checks;
    static void check(boolean ok, String what) { checks++; if (!ok && bad++ < 12) System.out.println("[gametest] WRONG " + what); }

    static final int W = 64, H = 64, BG = 0xFF00FF;

    /* Which pixels of a W x H screen does this paint? (a transparent-background sprite on magenta) */
    static boolean[] painted(Sprite s, TiledLayer t, Image img, int ix, int iy) {
        Image scr = Image.createImage(W, H);
        Graphics g = scr.getGraphics();
        g.setColor(BG);
        g.fillRect(0, 0, W, H);
        if (s != null) s.paint(g);
        if (t != null) t.paint(g);
        if (img != null) g.drawImage(img, ix, iy, 0);
        int[] px = new int[W * H];
        scr.getRGB(px, 0, W, 0, 0, W, H);
        boolean[] r = new boolean[W * H];
        for (int i = 0; i < r.length; i++) r[i] = (px[i] & 0xF8FCF8) != (BG & 0xF8FCF8);
        return r;
    }

    static Image random(Random r, int w, int h, int density) {
        int[] a = new int[w * h];
        for (int i = 0; i < a.length; i++) a[i] = (r.nextInt() & 15) < density ? 0xFF000000 | (r.nextInt() & 0x00FF00) | 0x2040 : 0;
        return Image.createRGBImage(a, w, h, true);
    }

    static int rnd(Random r, int n) { return (r.nextInt() & 0x7FFFFFFF) % n; }

    public static void main(String[] args) {
        Random r = new Random(42);
        for (int round = 0; round < 60; round++) {
            int fw = 3 + rnd(r, 12), fh = 3 + rnd(r, 12);
            Sprite a = new Sprite(random(r, fw * 3, fh * 2, 5), fw, fh);
            Sprite b = new Sprite(random(r, fh * 2, fw * 2, 6), fh, fw);
            a.setFrame(rnd(r, 6)); b.setFrame(rnd(r, 4));
            a.defineReferencePixel(rnd(r, fw), rnd(r, fh));
            for (int k = 0; k < 8; k++) {
                int px = 20 + rnd(r, 16), py = 20 + rnd(r, 16), ta = rnd(r, 8), tb = rnd(r, 8);
                a.setRefPixelPosition(px, py);
                int before = a.getRefPixelX() * 1000 + a.getRefPixelY();
                a.setTransform(ta);
                check(before == px * 1000 + py && a.getRefPixelX() == px && a.getRefPixelY() == py, "reference pixel, transform " + ta);
                check(a.getWidth() == (ta >= 4 ? fh : fw) && a.getHeight() == (ta >= 4 ? fw : fh), "size, transform " + ta);
                b.setPosition(18 + rnd(r, 20), 18 + rnd(r, 20));
                b.setTransform(tb);
                boolean[] pa = painted(a, null, null, 0, 0), pb = painted(b, null, null, 0, 0);
                boolean hit = false, ok = true;
                for (int i = 0; i < pa.length; i++) {
                    if (pa[i] && pb[i]) hit = true;
                    int x = i % W, y = i / W;
                    if (pa[i] && (x < a.getX() || y < a.getY() || x >= a.getX() + a.getWidth() || y >= a.getY() + a.getHeight())) ok = false;
                }
                check(ok, "painted outside its bounds");
                check(a.collidesWith(b, true) == hit, "pixel collision, transforms " + ta + " " + tb);
                check(b.collidesWith(a, true) == hit, "pixel collision (other way)");
                boolean box = a.getX() < b.getX() + b.getWidth() && b.getX() < a.getX() + a.getWidth() &&
                              a.getY() < b.getY() + b.getHeight() && b.getY() < a.getY() + a.getHeight();
                check(a.collidesWith(b, false) == box, "box collision");
                Image img = random(r, 9, 11, 7);
                int ix = 15 + rnd(r, 25), iy = 15 + rnd(r, 25);
                boolean[] pi = painted(null, null, img, ix, iy);
                hit = false;
                for (int i = 0; i < pa.length; i++) if (pa[i] && pi[i]) hit = true;
                check(a.collidesWith(img, ix, iy, true) == hit, "image collision");
            }
            TiledLayer t = new TiledLayer(5, 4, random(r, 24, 16, 4), 8, 8);
            int an = t.createAnimatedTile(2);
            for (int c = 0; c < 5; c++) for (int q = 0; q < 4; q++) t.setCell(c, q, rnd(r, 8) == 0 ? an : rnd(r, 7));
            t.setPosition(5 + rnd(r, 10), 6 + rnd(r, 10));
            boolean[] pt = painted(null, t, null, 0, 0);
            for (int k = 0; k < 4; k++) {
                a.setTransform(rnd(r, 8));
                a.setPosition(rnd(r, 45), rnd(r, 45));
                boolean[] pa = painted(a, null, null, 0, 0);
                boolean hit = false;
                for (int i = 0; i < pa.length; i++) if (pa[i] && pt[i]) hit = true;
                check(a.collidesWith(t, true) == hit, "tile collision");
            }
        }
        /* frame sequences and exceptions */
        Sprite s = new Sprite(random(r, 40, 10, 8), 10, 10);
        check(s.getRawFrameCount() == 4 && s.getFrameSequenceLength() == 4, "frame count");
        s.setFrameSequence(new int[] { 3, 1, 1 });
        s.prevFrame();
        check(s.getFrame() == 2 && s.getFrameSequenceLength() == 3, "sequence");
        s.nextFrame();
        check(s.getFrame() == 0, "sequence wraps");
        try { s.setFrame(3); check(false, "setFrame range"); } catch (IndexOutOfBoundsException e) { check(true, ""); }
        try { s.setTransform(8); check(false, "setTransform range"); } catch (IllegalArgumentException e) { check(true, ""); }
        try { new Sprite(random(r, 10, 10, 8), 3, 3); check(false, "frame size"); } catch (IllegalArgumentException e) { check(true, ""); }
        LayerManager m = new LayerManager();
        m.append(s);
        Sprite s2 = new Sprite(s);
        m.insert(s2, 0);
        check(m.getSize() == 2 && m.getLayerAt(0) == s2, "insert");
        m.append(s2);
        check(m.getSize() == 2 && m.getLayerAt(1) == s2, "append moves");
        nokia(r);
        System.out.println("[gametest] done, " + checks + " checks, " + bad + " wrong");
    }

    /* Nokia drawPixels / getPixels against createRGBImage + drawImage / getRGB */
    static void nokia(Random r) {
        int[] formats = { 4444, 444, 1555, 555, 565 };
        for (int round = 0; round < 60; round++) {
            int f = formats[round % 5], w = 1 + rnd(r, 30), h = 1 + rnd(r, 20), scan = w + rnd(r, 5), off = rnd(r, 9);
            short[] px = new short[off + scan * h];
            for (int i = 0; i < px.length; i++) px[i] = (short) (r.nextInt() | ((i & 3) == 0 ? 0xF000 : 0));
            int[] argb = new int[w * h];
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int p = px[off + y * scan + x] & 0xFFFF;
                    int a = f == 4444 ? (p >> 12) * 17 : f == 1555 ? ((p & 0x8000) != 0 ? 255 : 0) : 255, c;
                    if (f == 4444 || f == 444) c = (p >> 8 & 15) * 17 << 16 | (p >> 4 & 15) * 17 << 8 | (p & 15) * 17;
                    else if (f == 565) c = (p >> 11) << 19 | (p >> 5 & 63) << 10 | (p & 31) << 3;
                    else c = (p >> 10 & 31) << 19 | (p >> 5 & 31) << 11 | (p & 31) << 3;
                    argb[y * w + x] = a << 24 | c;
                }
            Image one = Image.createImage(W, H), two = Image.createImage(W, H);
            Graphics g1 = one.getGraphics(), g2 = two.getGraphics();
            int dx = rnd(r, 70) - 15, dy = rnd(r, 70) - 12, tx = rnd(r, 9) - 4, cx = rnd(r, 30), cw = 10 + rnd(r, 50);
            g1.setColor(0x305070); g1.fillRect(0, 0, W, H); g1.translate(tx, 0); g1.clipRect(cx, 3, cw, 50);
            g2.setColor(0x305070); g2.fillRect(0, 0, W, H); g2.translate(tx, 0); g2.clipRect(cx, 3, cw, 50);
            com.nokia.mid.ui.DirectUtils.getDirectGraphics(g1).drawPixels(px, true, off, scan, dx, dy, w, h, 0, f);
            g2.drawImage(Image.createRGBImage(argb, w, h, true), dx, dy, 0);
            int[] a = new int[W * H], b = new int[W * H], c = new int[W * H];
            one.getRGB(a, 0, W, 0, 0, W, H);
            two.getRGB(b, 0, W, 0, 0, W, H);
            boolean same = true;
            for (int i = 0; i < a.length; i++) if (a[i] != b[i]) same = false;
            check(same, "drawPixels " + f);
            com.nokia.mid.ui.DirectUtils.getDirectGraphics(g1).getPixels(c, 0, W, -tx, 0, W, H, 8888);
            same = true;
            for (int i = 0; i < a.length; i++) if (a[i] != c[i]) same = false;
            check(same, "getPixels");
        }
    }
}
