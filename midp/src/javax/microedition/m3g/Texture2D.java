package javax.microedition.m3g;

public class Texture2D extends Transformable {
    public static final int FILTER_BASE_LEVEL = 208, FILTER_LINEAR = 209, FILTER_NEAREST = 210;
    public static final int FUNC_ADD = 224, FUNC_BLEND = 225, FUNC_DECAL = 226, FUNC_MODULATE = 227, FUNC_REPLACE = 228;
    public static final int WRAP_CLAMP = 240, WRAP_REPEAT = 241;
    Image2D image;
    int func = FUNC_MODULATE, color, wrapS = WRAP_REPEAT, wrapT = WRAP_REPEAT, levelFilter = FILTER_BASE_LEVEL, imageFilter = FILTER_NEAREST;

    public Texture2D(Image2D i) { setImage(i); }
    public void setImage(Image2D i) {
        if (i == null) throw new NullPointerException();
        if (!i.pow2()) throw new IllegalArgumentException("size");
        image = i;
    }
    public Image2D getImage() { return image; }
    public void setFiltering(int level, int img) {
        if (level < FILTER_BASE_LEVEL || level > FILTER_NEAREST || img < FILTER_LINEAR || img > FILTER_NEAREST) throw new IllegalArgumentException();
        levelFilter = level; imageFilter = img;
    }
    public int getLevelFilter() { return levelFilter; }
    public int getImageFilter() { return imageFilter; }
    public void setWrapping(int s, int t) {
        if ((s != WRAP_CLAMP && s != WRAP_REPEAT) || (t != WRAP_CLAMP && t != WRAP_REPEAT)) throw new IllegalArgumentException();
        wrapS = s; wrapT = t;
    }
    public int getWrappingS() { return wrapS; }
    public int getWrappingT() { return wrapT; }
    public void setBlending(int f) { if (f < FUNC_ADD || f > FUNC_REPLACE) throw new IllegalArgumentException(); func = f; }
    public int getBlending() { return func; }
    public void setBlendColor(int rgb) { color = rgb & 0xFFFFFF; }
    public int getBlendColor() { return color; }
    boolean animates(int p) { return p == AnimationTrack.COLOR || super.animates(p); }
    void set(int p, float[] v, int n) { if (p == AnimationTrack.COLOR) color = Material.rgb(v); else super.set(p, v, n); }
    int refs(Object3D[] r) { return ref(r, super.refs(r), image); }
    Object3D copy() {
        Texture2D t = new Texture2D(image);
        base(t);
        t.func = func; t.color = color; t.wrapS = wrapS; t.wrapT = wrapT; t.levelFilter = levelFilter; t.imageFilter = imageFilter;
        return t;
    }
}
