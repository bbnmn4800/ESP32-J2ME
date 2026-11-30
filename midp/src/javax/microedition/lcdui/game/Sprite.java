package javax.microedition.lcdui.game;

import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;

/** MIDP 2.0 Sprite: an image split into equal frames, with transforms, a reference pixel and collisions. */
public class Sprite extends Layer {
    public static final int TRANS_NONE = 0, TRANS_MIRROR_ROT180 = 1, TRANS_MIRROR = 2, TRANS_ROT180 = 3,
        TRANS_MIRROR_ROT270 = 4, TRANS_ROT90 = 5, TRANS_ROT270 = 6, TRANS_MIRROR_ROT90 = 7;
    private static final int SWAP = 4;                  // transforms that exchange width and height

    private Image image;
    private int fw, fh, cols, frameCount;               // untransformed frame size
    private int[] sequence;                             // null = all raw frames in order
    private int index;                                  // position in the sequence
    private int transform;
    private int refX, refY;                             // reference pixel, in the untransformed frame
    private int cx, cy, cw, ch;                         // collision rectangle, likewise

    public Sprite(Image image) { this(image, image.getWidth(), image.getHeight()); }

    public Sprite(Image image, int frameWidth, int frameHeight) {
        super(frameWidth, frameHeight);
        initFrames(image, frameWidth, frameHeight);
        cw = frameWidth; ch = frameHeight;
    }

    public Sprite(Sprite s) {
        super(s != null ? s.width : 0, s != null ? s.height : 0);
        if (s == null) throw new NullPointerException();
        image = s.image; fw = s.fw; fh = s.fh; cols = s.cols; frameCount = s.frameCount;
        if (s.sequence != null) {
            sequence = new int[s.sequence.length];
            System.arraycopy(s.sequence, 0, sequence, 0, sequence.length);
        }
        index = s.index; transform = s.transform; refX = s.refX; refY = s.refY;
        cx = s.cx; cy = s.cy; cw = s.cw; ch = s.ch;
        x = s.x; y = s.y; visible = s.visible;
    }

    private void initFrames(Image img, int w, int h) {
        if (img == null) throw new NullPointerException();
        if (w < 1 || h < 1 || img.getWidth() % w != 0 || img.getHeight() % h != 0) throw new IllegalArgumentException();
        image = img; fw = w; fh = h;
        cols = img.getWidth() / w;
        frameCount = cols * (img.getHeight() / h);
    }

    /* ---- frames ---- */
    public void setFrame(int sequenceIndex) {
        if (sequenceIndex < 0 || sequenceIndex >= getFrameSequenceLength()) throw new IndexOutOfBoundsException();
        index = sequenceIndex;
    }
    public final int getFrame() { return index; }
    public int getRawFrameCount() { return frameCount; }
    public int getFrameSequenceLength() { return sequence != null ? sequence.length : frameCount; }
    public void nextFrame() { index = index + 1 < getFrameSequenceLength() ? index + 1 : 0; }
    public void prevFrame() { index = index > 0 ? index - 1 : getFrameSequenceLength() - 1; }

    public void setFrameSequence(int[] seq) {
        if (seq == null) { sequence = null; index = 0; return; }
        if (seq.length < 1) throw new IllegalArgumentException();
        for (int i = 0; i < seq.length; i++) if (seq[i] < 0 || seq[i] >= frameCount) throw new ArrayIndexOutOfBoundsException();
        int[] copy = new int[seq.length];
        System.arraycopy(seq, 0, copy, 0, seq.length);
        sequence = copy;
        index = 0;
    }

    public void setImage(Image img, int frameWidth, int frameHeight) {
        int oldCount = frameCount, oldW = fw, oldH = fh;
        int rx = getRefPixelX(), ry = getRefPixelY();
        initFrames(img, frameWidth, frameHeight);
        if (frameCount < oldCount) { sequence = null; index = 0; }          // the old sequence may not exist any more
        if (fw != oldW || fh != oldH) {
            cx = cy = 0; cw = fw; ch = fh;
            x = rx - mapX(refX, refY, transform);                           // the reference pixel stays where it is
            y = ry - mapY(refX, refY, transform);
            width = (transform & SWAP) != 0 ? fh : fw;
            height = (transform & SWAP) != 0 ? fw : fh;
        }
    }

    private int rawFrame() { return sequence != null ? sequence[index] : index; }

    /* ---- transforms: where a point of the untransformed frame ends up ---- */
    private int mapX(int px, int py, int t) {
        switch (t) {
            case TRANS_NONE: case TRANS_MIRROR_ROT180: return px;
            case TRANS_MIRROR: case TRANS_ROT180: return fw - px - 1;
            case TRANS_ROT270: case TRANS_MIRROR_ROT270: return py;
            default: return fh - py - 1;                                    // ROT90, MIRROR_ROT90
        }
    }
    private int mapY(int px, int py, int t) {
        switch (t) {
            case TRANS_NONE: case TRANS_MIRROR: return py;
            case TRANS_MIRROR_ROT180: case TRANS_ROT180: return fh - py - 1;
            case TRANS_ROT90: case TRANS_MIRROR_ROT270: return px;
            default: return fw - px - 1;                                    // ROT270, MIRROR_ROT90
        }
    }

    public void setTransform(int t) {
        if (t < 0 || t > 7) throw new IllegalArgumentException();
        x += mapX(refX, refY, transform) - mapX(refX, refY, t);
        y += mapY(refX, refY, transform) - mapY(refX, refY, t);
        transform = t;
        width = (t & SWAP) != 0 ? fh : fw;
        height = (t & SWAP) != 0 ? fw : fh;
    }

    public void defineReferencePixel(int px, int py) { refX = px; refY = py; }
    public void setRefPixelPosition(int px, int py) {
        x = px - mapX(refX, refY, transform);
        y = py - mapY(refX, refY, transform);
    }
    public int getRefPixelX() { return x + mapX(refX, refY, transform); }
    public int getRefPixelY() { return y + mapY(refX, refY, transform); }

    public final void paint(Graphics g) {
        if (g == null) throw new NullPointerException();
        if (!visible) return;
        int f = rawFrame();
        g.drawRegion(image, (f % cols) * fw, (f / cols) * fh, fw, fh, transform, x, y, Graphics.TOP | Graphics.LEFT);
    }

    /* ---- collisions ---- */
    public void defineCollisionRectangle(int px, int py, int w, int h) {
        if (w < 0 || h < 0) throw new IllegalArgumentException();
        cx = px; cy = py; cw = w; ch = h;
    }

    /* The collision rectangle as it is painted (transformed), in the coordinates of the Layer. */
    private int left() {
        switch (transform) {
            case TRANS_NONE: case TRANS_MIRROR_ROT180: return x + cx;
            case TRANS_MIRROR: case TRANS_ROT180: return x + fw - cx - cw;
            case TRANS_ROT270: case TRANS_MIRROR_ROT270: return x + cy;
            default: return x + fh - cy - ch;
        }
    }
    private int top() {
        switch (transform) {
            case TRANS_NONE: case TRANS_MIRROR: return y + cy;
            case TRANS_MIRROR_ROT180: case TRANS_ROT180: return y + fh - cy - ch;
            case TRANS_ROT90: case TRANS_MIRROR_ROT270: return y + cx;
            default: return y + fw - cx - cw;
        }
    }
    private int boxW() { return (transform & SWAP) != 0 ? ch : cw; }
    private int boxH() { return (transform & SWAP) != 0 ? cw : ch; }

    /* Any opaque pixel of this sprite, inside its collision rectangle and the rectangle (l, t)-(r, b), that meets
     * an opaque pixel of a frame of another image painted at (ox, oy)? */
    private boolean pixels(int l, int t, int r, int b, Image img, int sx, int sy, int sw, int sh, int xf, int ox, int oy) {
        l = Math.max(l, Math.max(left(), x));
        t = Math.max(t, Math.max(top(), y));
        r = Math.min(r, Math.min(left() + boxW(), x + width));
        b = Math.min(b, Math.min(top() + boxH(), y + height));
        if (l >= r || t >= b) return false;
        int f = rawFrame();
        return Image.overlap(image, (f % cols) * fw, (f / cols) * fh, fw, fh, transform, l - x, t - y,
                             img, sx, sy, sw, sh, xf, l - ox, t - oy, r - l, b - t);
    }

    public final boolean collidesWith(Sprite s, boolean pixelLevel) {
        if (!visible || !s.visible) return false;
        int l = Math.max(left(), s.left()), t = Math.max(top(), s.top());
        int r = Math.min(left() + boxW(), s.left() + s.boxW()), b = Math.min(top() + boxH(), s.top() + s.boxH());
        if (l >= r || t >= b) return false;
        if (!pixelLevel) return true;
        l = Math.max(l, s.x); t = Math.max(t, s.y);
        r = Math.min(r, s.x + s.width); b = Math.min(b, s.y + s.height);
        int f = s.rawFrame();
        return pixels(l, t, r, b, s.image, (f % s.cols) * s.fw, (f / s.cols) * s.fh, s.fw, s.fh, s.transform, s.x, s.y);
    }

    public final boolean collidesWith(TiledLayer layer, boolean pixelLevel) {
        if (!visible || !layer.visible) return false;
        int tw = layer.getCellWidth(), th = layer.getCellHeight();
        int l = Math.max(left(), layer.x), t = Math.max(top(), layer.y);
        int r = Math.min(left() + boxW(), layer.x + layer.width), b = Math.min(top() + boxH(), layer.y + layer.height);
        if (l >= r || t >= b) return false;
        int c1 = (l - layer.x) / tw, c2 = (r - 1 - layer.x) / tw, r1 = (t - layer.y) / th, r2 = (b - 1 - layer.y) / th;
        for (int row = r1; row <= r2; row++)
            for (int col = c1; col <= c2; col++) {
                int tile = layer.staticTile(col, row);
                if (tile == 0) continue;
                if (!pixelLevel) return true;
                int ox = layer.x + col * tw, oy = layer.y + row * th;
                if (pixels(Math.max(l, ox), Math.max(t, oy), Math.min(r, ox + tw), Math.min(b, oy + th),
                           layer.image, layer.tileX(tile), layer.tileY(tile), tw, th, TRANS_NONE, ox, oy)) return true;
            }
        return false;
    }

    public final boolean collidesWith(Image img, int ix, int iy, boolean pixelLevel) {
        if (!visible) return false;
        int w = img.getWidth(), h = img.getHeight();
        int l = Math.max(left(), ix), t = Math.max(top(), iy);
        int r = Math.min(left() + boxW(), ix + w), b = Math.min(top() + boxH(), iy + h);
        if (l >= r || t >= b) return false;
        return !pixelLevel || pixels(l, t, r, b, img, 0, 0, w, h, TRANS_NONE, ix, iy);
    }
}
