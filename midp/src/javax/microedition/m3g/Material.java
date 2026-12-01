package javax.microedition.m3g;

public class Material extends Object3D {
    public static final int AMBIENT = 1024, DIFFUSE = 2048, EMISSIVE = 4096, SPECULAR = 8192;
    int ambient = 0x333333, diffuse = 0xFFCCCCCC, emissive, specular;
    float shininess;
    boolean tracking;

    public Material() {}
    public void setColor(int target, int argb) {
        if ((target & (AMBIENT | DIFFUSE | EMISSIVE | SPECULAR)) == 0 || (target & ~(AMBIENT | DIFFUSE | EMISSIVE | SPECULAR)) != 0) throw new IllegalArgumentException();
        if ((target & AMBIENT) != 0) ambient = argb & 0xFFFFFF;
        if ((target & DIFFUSE) != 0) diffuse = argb;
        if ((target & EMISSIVE) != 0) emissive = argb & 0xFFFFFF;
        if ((target & SPECULAR) != 0) specular = argb & 0xFFFFFF;
    }
    public int getColor(int target) {
        switch (target) {
            case AMBIENT: return ambient;
            case DIFFUSE: return diffuse;
            case EMISSIVE: return emissive;
            case SPECULAR: return specular;
        }
        throw new IllegalArgumentException();
    }
    public void setShininess(float s) { if (s < 0 || s > 128) throw new IllegalArgumentException(); shininess = s; }
    public float getShininess() { return shininess; }
    public void setVertexColorTrackingEnable(boolean e) { tracking = e; }
    public boolean isVertexColorTrackingEnabled() { return tracking; }

    static int byteOf(float v) { return v <= 0 ? 0 : v >= 1 ? 255 : (int) (v * 255 + 0.5f); }
    static int rgb(float[] v) { return byteOf(v[0]) << 16 | byteOf(v[1]) << 8 | byteOf(v[2]); }
    boolean animates(int p) {
        return p == AnimationTrack.ALPHA || p == AnimationTrack.AMBIENT_COLOR || p == AnimationTrack.DIFFUSE_COLOR || p == AnimationTrack.EMISSIVE_COLOR
            || p == AnimationTrack.SPECULAR_COLOR || p == AnimationTrack.SHININESS;
    }
    void set(int p, float[] v, int n) {
        switch (p) {
            case AnimationTrack.ALPHA: diffuse = diffuse & 0xFFFFFF | byteOf(v[0]) << 24; break;
            case AnimationTrack.AMBIENT_COLOR: ambient = rgb(v); break;
            case AnimationTrack.DIFFUSE_COLOR: diffuse = diffuse & 0xFF000000 | rgb(v); break;
            case AnimationTrack.EMISSIVE_COLOR: emissive = rgb(v); break;
            case AnimationTrack.SPECULAR_COLOR: specular = rgb(v); break;
            case AnimationTrack.SHININESS: shininess = v[0] < 0 ? 0 : v[0] > 128 ? 128 : v[0]; break;
        }
    }
    Object3D copy() {
        Material m = new Material();
        base(m);
        m.ambient = ambient; m.diffuse = diffuse; m.emissive = emissive; m.specular = specular; m.shininess = shininess; m.tracking = tracking;
        return m;
    }
}
