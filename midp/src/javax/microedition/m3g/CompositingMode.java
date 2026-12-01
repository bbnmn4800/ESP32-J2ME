package javax.microedition.m3g;

public class CompositingMode extends Object3D {
    public static final int ALPHA = 64, ALPHA_ADD = 65, MODULATE = 66, MODULATE_X2 = 67, REPLACE = 68;
    int blending = REPLACE, threshold;
    float thresholdF, factor, units;
    boolean depthTest = true, depthWrite = true, colorWrite = true, alphaWrite = true;

    public CompositingMode() {}
    public void setBlending(int m) { if (m < ALPHA || m > REPLACE) throw new IllegalArgumentException(); blending = m; }
    public int getBlending() { return blending; }
    public void setAlphaThreshold(float t) {
        if (t < 0 || t > 1) throw new IllegalArgumentException();
        thresholdF = t;
        threshold = (int) (t * 255 + 0.999f);               // a fragment passes if alpha >= threshold
    }
    public float getAlphaThreshold() { return thresholdF; }
    public void setAlphaWriteEnable(boolean e) { alphaWrite = e; }
    public boolean isAlphaWriteEnabled() { return alphaWrite; }
    public void setColorWriteEnable(boolean e) { colorWrite = e; }
    public boolean isColorWriteEnabled() { return colorWrite; }
    public void setDepthWriteEnable(boolean e) { depthWrite = e; }
    public boolean isDepthWriteEnabled() { return depthWrite; }
    public void setDepthTestEnable(boolean e) { depthTest = e; }
    public boolean isDepthTestEnabled() { return depthTest; }
    public void setDepthOffset(float f, float u) { factor = f; units = u; }
    public float getDepthOffsetFactor() { return factor; }
    public float getDepthOffsetUnits() { return units; }
    Object3D copy() {
        CompositingMode c = new CompositingMode();
        base(c);
        c.blending = blending; c.threshold = threshold; c.thresholdF = thresholdF; c.factor = factor; c.units = units;
        c.depthTest = depthTest; c.depthWrite = depthWrite; c.colorWrite = colorWrite; c.alphaWrite = alphaWrite;
        return c;
    }
}
