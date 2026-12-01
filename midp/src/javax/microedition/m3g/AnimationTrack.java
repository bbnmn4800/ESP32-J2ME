package javax.microedition.m3g;

public class AnimationTrack extends Object3D {
    public static final int ALPHA = 256, AMBIENT_COLOR = 257, COLOR = 258, CROP = 259, DENSITY = 260, DIFFUSE_COLOR = 261,
        EMISSIVE_COLOR = 262, FAR_DISTANCE = 263, FIELD_OF_VIEW = 264, INTENSITY = 265, MORPH_WEIGHTS = 266, NEAR_DISTANCE = 267,
        ORIENTATION = 268, PICKABILITY = 269, SCALE = 270, SHININESS = 271, SPECULAR_COLOR = 272, SPOT_ANGLE = 273,
        SPOT_EXPONENT = 274, TRANSLATION = 275, VISIBILITY = 276;

    KeyframeSequence sequence;
    final int property;
    AnimationController controller;

    public AnimationTrack(KeyframeSequence s, int p) {
        if (s == null) throw new NullPointerException();
        if (p < ALPHA || p > VISIBILITY) throw new IllegalArgumentException();
        int c = components(p);
        if (c != 0 && c != s.comps) throw new IllegalArgumentException("keyframe size");
        if (p == COLOR && s.comps != 3) throw new IllegalArgumentException();
        if (p == SCALE && s.comps != 1 && s.comps != 3) throw new IllegalArgumentException();
        if (p == CROP && s.comps != 2 && s.comps != 4) throw new IllegalArgumentException();
        sequence = s;
        property = p;
    }
    public void setController(AnimationController c) { controller = c; }
    public AnimationController getController() { return controller; }
    public KeyframeSequence getKeyframeSequence() { return sequence; }
    public int getTargetProperty() { return property; }
    int refs(Object3D[] r) { return ref(r, ref(r, super.refs(r), sequence), controller); }
    Object3D copy() {
        AnimationTrack t = new AnimationTrack(sequence, property);
        base(t);
        t.controller = controller;
        return t;
    }
}
