package javax.microedition.m3g;

public class Light extends Node {
    public static final int AMBIENT = 128, DIRECTIONAL = 129, OMNI = 130, SPOT = 131;
    int mode = DIRECTIONAL, color = 0xFFFFFF;
    float intensity = 1, spotAngle = 45, spotExponent;
    float a0 = 1, a1, a2;

    public Light() {}
    public void setMode(int m) { if (m < AMBIENT || m > SPOT) throw new IllegalArgumentException(); mode = m; }
    public int getMode() { return mode; }
    public void setIntensity(float i) { intensity = i; }
    public float getIntensity() { return intensity; }
    public void setColor(int rgb) { color = rgb & 0xFFFFFF; }
    public int getColor() { return color; }
    public void setSpotAngle(float a) { if (a < 0 || a > 90) throw new IllegalArgumentException(); spotAngle = a; }
    public float getSpotAngle() { return spotAngle; }
    public void setSpotExponent(float e) { if (e < 0 || e > 128) throw new IllegalArgumentException(); spotExponent = e; }
    public float getSpotExponent() { return spotExponent; }
    public void setAttenuation(float constant, float linear, float quadratic) {
        if (constant < 0 || linear < 0 || quadratic < 0 || (constant == 0 && linear == 0 && quadratic == 0)) throw new IllegalArgumentException();
        a0 = constant; a1 = linear; a2 = quadratic;
    }
    public float getConstantAttenuation() { return a0; }
    public float getLinearAttenuation() { return a1; }
    public float getQuadraticAttenuation() { return a2; }

    boolean animates(int p) {
        return p == AnimationTrack.COLOR || p == AnimationTrack.INTENSITY || p == AnimationTrack.SPOT_ANGLE || p == AnimationTrack.SPOT_EXPONENT || super.animates(p);
    }
    void set(int p, float[] v, int n) {
        switch (p) {
            case AnimationTrack.COLOR: color = Material.rgb(v); break;
            case AnimationTrack.INTENSITY: intensity = v[0]; break;
            case AnimationTrack.SPOT_ANGLE: spotAngle = v[0] < 0 ? 0 : v[0] > 90 ? 90 : v[0]; break;
            case AnimationTrack.SPOT_EXPONENT: spotExponent = v[0] < 0 ? 0 : v[0] > 128 ? 128 : v[0]; break;
            default: super.set(p, v, n);
        }
    }
    Object3D copy() { Light l = new Light(); base(l); return l; }
    void base(Object3D o) {
        super.base(o);
        Light l = (Light) o;
        l.mode = mode; l.color = color; l.intensity = intensity; l.spotAngle = spotAngle; l.spotExponent = spotExponent;
        l.a0 = a0; l.a1 = a1; l.a2 = a2;
    }
}
