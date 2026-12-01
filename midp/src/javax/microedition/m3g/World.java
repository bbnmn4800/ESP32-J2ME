package javax.microedition.m3g;

public class World extends Group {
    Camera camera;
    Background background;

    public World() {}
    public void setActiveCamera(Camera c) { if (c == null) throw new NullPointerException(); camera = c; }
    public Camera getActiveCamera() { return camera; }
    public void setBackground(Background b) { background = b; }
    public Background getBackground() { return background; }

    int animateRefs(int time, int mark, int valid) {
        valid = super.animateRefs(time, mark, valid);
        valid = sub(camera, time, mark, valid);
        return sub(background, time, mark, valid);
    }
    int refs(Object3D[] r) { return ref(r, ref(r, super.refs(r), camera), background); }
    Object3D copy() { World w = new World(); base(w); return w; }
    void base(Object3D o) { super.base(o); ((World) o).camera = camera; ((World) o).background = background; }
    void remap(java.util.Hashtable map) {
        super.remap(map);
        if (camera != null && map.get(camera) != null) camera = (Camera) map.get(camera);
    }
}
