package javax.microedition.m3g;

public class Sprite3D extends Node {
    final boolean scaled;
    Image2D image;
    Appearance app;
    int cropX, cropY, cropW, cropH;

    public Sprite3D(boolean scaled, Image2D image, Appearance a) { this.scaled = scaled; setImage(image); app = a; }
    public boolean isScaled() { return scaled; }
    public void setAppearance(Appearance a) { app = a; }
    public Appearance getAppearance() { return app; }
    public void setImage(Image2D i) {
        if (i == null) throw new NullPointerException();
        image = i; cropX = cropY = 0; cropW = i.w; cropH = i.h;
    }
    public Image2D getImage() { return image; }
    public void setCrop(int x, int y, int w, int h) { cropX = x; cropY = y; cropW = w; cropH = h; }
    public int getCropX() { return cropX; }
    public int getCropY() { return cropY; }
    public int getCropWidth() { return cropW; }
    public int getCropHeight() { return cropH; }
    boolean animates(int p) { return p == AnimationTrack.CROP || super.animates(p); }
    void set(int p, float[] v, int n) {
        if (p != AnimationTrack.CROP) { super.set(p, v, n); return; }
        cropX = Math.round(v[0]); cropY = Math.round(v[1]);
        if (n == 4) { cropW = Math.round(v[2]); cropH = Math.round(v[3]); }
    }
    int animateRefs(int time, int mark, int valid) { return sub(app, time, mark, valid); }
    int refs(Object3D[] r) { return ref(r, ref(r, super.refs(r), image), app); }
    Object3D copy() {
        Sprite3D s = new Sprite3D(scaled, image, app);
        base(s);
        s.setCrop(cropX, cropY, cropW, cropH);
        return s;
    }
}
