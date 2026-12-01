package javax.microedition.m3g;

public class PolygonMode extends Object3D {
    public static final int CULL_BACK = 160, CULL_FRONT = 161, CULL_NONE = 162;
    public static final int SHADE_FLAT = 164, SHADE_SMOOTH = 165;
    public static final int WINDING_CCW = 168, WINDING_CW = 169;
    int culling = CULL_BACK, shading = SHADE_SMOOTH, winding = WINDING_CCW;
    boolean twoSided, localCamera, perspective;

    public PolygonMode() {}
    public void setCulling(int m) { if (m < CULL_BACK || m > CULL_NONE) throw new IllegalArgumentException(); culling = m; }
    public int getCulling() { return culling; }
    public void setWinding(int m) { if (m != WINDING_CCW && m != WINDING_CW) throw new IllegalArgumentException(); winding = m; }
    public int getWinding() { return winding; }
    public void setShading(int m) { if (m != SHADE_FLAT && m != SHADE_SMOOTH) throw new IllegalArgumentException(); shading = m; }
    public int getShading() { return shading; }
    public void setTwoSidedLightingEnable(boolean e) { twoSided = e; }
    public boolean isTwoSidedLightingEnabled() { return twoSided; }
    public void setLocalCameraLightingEnable(boolean e) { localCamera = e; }
    public boolean isLocalCameraLightingEnabled() { return localCamera; }
    public void setPerspectiveCorrectionEnable(boolean e) { perspective = e; }
    public boolean isPerspectiveCorrectionEnabled() { return perspective; }
    Object3D copy() {
        PolygonMode p = new PolygonMode();
        base(p);
        p.culling = culling; p.shading = shading; p.winding = winding; p.twoSided = twoSided; p.localCamera = localCamera; p.perspective = perspective;
        return p;
    }
}
