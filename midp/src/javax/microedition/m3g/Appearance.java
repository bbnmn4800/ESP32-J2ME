package javax.microedition.m3g;

public class Appearance extends Object3D {
    int layer;
    CompositingMode comp;
    Fog fog;
    PolygonMode poly;
    Material material;
    Texture2D tex0, tex1;

    public Appearance() {}
    public void setLayer(int l) { if (l < -63 || l > 63) throw new IndexOutOfBoundsException(); layer = l; }
    public int getLayer() { return layer; }
    public void setFog(Fog f) { fog = f; }
    public Fog getFog() { return fog; }
    public void setPolygonMode(PolygonMode p) { poly = p; }
    public PolygonMode getPolygonMode() { return poly; }
    public void setCompositingMode(CompositingMode c) { comp = c; }
    public CompositingMode getCompositingMode() { return comp; }
    public void setMaterial(Material m) { material = m; }
    public Material getMaterial() { return material; }
    public void setTexture(int i, Texture2D t) {
        if (i < 0 || i > 1) throw new IndexOutOfBoundsException();
        if (i == 0) tex0 = t; else tex1 = t;
    }
    public Texture2D getTexture(int i) {
        if (i < 0 || i > 1) throw new IndexOutOfBoundsException();
        return i == 0 ? tex0 : tex1;
    }
    int animateRefs(int time, int mark, int valid) {
        valid = sub(comp, time, mark, valid);
        valid = sub(fog, time, mark, valid);
        valid = sub(material, time, mark, valid);
        valid = sub(tex0, time, mark, valid);
        return sub(tex1, time, mark, valid);
    }
    int refs(Object3D[] r) {
        int n = ref(r, super.refs(r), comp);
        n = ref(r, ref(r, ref(r, n, fog), poly), material);
        return ref(r, ref(r, n, tex0), tex1);
    }
    Object3D copy() {
        Appearance a = new Appearance();
        base(a);
        a.layer = layer; a.comp = comp; a.fog = fog; a.poly = poly; a.material = material; a.tex0 = tex0; a.tex1 = tex1;
        return a;
    }
}
