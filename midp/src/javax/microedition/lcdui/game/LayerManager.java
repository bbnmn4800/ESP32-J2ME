package javax.microedition.lcdui.game;

import java.util.Vector;
import javax.microedition.lcdui.Graphics;

/** MIDP 2.0 LayerManager: layers painted through a view window. Index 0 is closest to the viewer. */
public class LayerManager {
    private final Vector layers = new Vector();
    private int vx, vy, vw = Integer.MAX_VALUE, vh = Integer.MAX_VALUE;

    public LayerManager() {}

    public void append(Layer l) {
        if (l == null) throw new NullPointerException();
        layers.removeElement(l);
        layers.addElement(l);
    }
    public void insert(Layer l, int index) {
        if (l == null) throw new NullPointerException();
        int others = layers.contains(l) ? layers.size() - 1 : layers.size();     // (it is moved if it is already here)
        if (index < 0 || index > others) throw new IndexOutOfBoundsException();
        layers.removeElement(l);
        layers.insertElementAt(l, index);
    }
    public void remove(Layer l) {
        if (l == null) throw new NullPointerException();
        layers.removeElement(l);
    }
    public Layer getLayerAt(int index) {
        if (index < 0 || index >= layers.size()) throw new IndexOutOfBoundsException();
        return (Layer) layers.elementAt(index);
    }
    public int getSize() { return layers.size(); }
    public void setViewWindow(int x, int y, int width, int height) {
        if (width < 0 || height < 0) throw new IllegalArgumentException();
        vx = x; vy = y; vw = width; vh = height;
    }

    public void paint(Graphics g, int x, int y) {
        int cx = g.getClipX(), cy = g.getClipY(), cw = g.getClipWidth(), ch = g.getClipHeight();
        g.clipRect(x, y, vw, vh);
        g.translate(x - vx, y - vy);
        for (int i = layers.size() - 1; i >= 0; i--) {
            Layer l = (Layer) layers.elementAt(i);
            if (l.visible) l.paint(g);
        }
        g.translate(vx - x, vy - y);
        g.setClip(cx, cy, cw, ch);
    }
}
