package javax.microedition.m3g;

public class Background extends Object3D {
    public static final int BORDER = 32, REPEAT = 33;
    int color;
    boolean colorClear = true, depthClear = true;
    Image2D image;
    int modeX = BORDER, modeY = BORDER, cropX, cropY, cropW, cropH;

    public Background() {}
    public void setColor(int argb) { color = argb; }
    public int getColor() { return color; }
    public void setColorClearEnable(boolean e) { colorClear = e; }
    public boolean isColorClearEnabled() { return colorClear; }
    public void setDepthClearEnable(boolean e) { depthClear = e; }
    public boolean isDepthClearEnabled() { return depthClear; }
    public void setImage(Image2D i) {
        if (i != null) {
            if (i.format != Image2D.RGB && i.format != Image2D.RGBA) throw new IllegalArgumentException();
            cropX = cropY = 0; cropW = i.w; cropH = i.h;
        }
        image = i;
    }
    public Image2D getImage() { return image; }
    public void setImageMode(int x, int y) {
        if ((x != BORDER && x != REPEAT) || (y != BORDER && y != REPEAT)) throw new IllegalArgumentException();
        modeX = x; modeY = y;
    }
    public int getImageModeX() { return modeX; }
    public int getImageModeY() { return modeY; }
    public void setCrop(int x, int y, int w, int h) { if (w < 0 || h < 0) throw new IllegalArgumentException(); cropX = x; cropY = y; cropW = w; cropH = h; }
    public int getCropX() { return cropX; }
    public int getCropY() { return cropY; }
    public int getCropWidth() { return cropW; }
    public int getCropHeight() { return cropH; }
    boolean animates(int p) { return p == AnimationTrack.ALPHA || p == AnimationTrack.COLOR || p == AnimationTrack.CROP; }
    void set(int p, float[] v, int n) {
        switch (p) {
            case AnimationTrack.ALPHA: color = color & 0xFFFFFF | Material.byteOf(v[0]) << 24; break;
            case AnimationTrack.COLOR: color = color & 0xFF000000 | Material.rgb(v); break;
            case AnimationTrack.CROP:
                cropX = Math.round(v[0]); cropY = Math.round(v[1]);
                if (n == 4) { cropW = Math.max(0, Math.round(v[2])); cropH = Math.max(0, Math.round(v[3])); }
        }
    }
    int refs(Object3D[] r) { return ref(r, super.refs(r), image); }
    Object3D copy() {
        Background b = new Background();
        base(b);
        b.color = color; b.colorClear = colorClear; b.depthClear = depthClear; b.image = image; b.modeX = modeX; b.modeY = modeY;
        b.cropX = cropX; b.cropY = cropY; b.cropW = cropW; b.cropH = cropH;
        return b;
    }
}
