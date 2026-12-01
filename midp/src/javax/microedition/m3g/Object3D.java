package javax.microedition.m3g;

public abstract class Object3D {
    int userID;
    Object userObject;
    AnimationTrack[] tracks;
    int nTracks;
    int stamp;                  // traversals: the last one that was here

    Object3D() {}

    public void setUserID(int id) { userID = id; }
    public int getUserID() { return userID; }
    public void setUserObject(Object o) { userObject = o; }
    public Object getUserObject() { return userObject; }

    public void addAnimationTrack(AnimationTrack t) {
        if (t == null) throw new NullPointerException();
        if (!animates(t.property)) throw new IllegalArgumentException("property " + t.property);
        int c = components(t.property);
        if (c != 0 && c != t.sequence.comps) throw new IllegalArgumentException("keyframe size");
        for (int i = 0; i < nTracks; i++) {
            if (tracks[i] == t) throw new IllegalArgumentException("track is there already");
            if (tracks[i].property == t.property && tracks[i].sequence.comps != t.sequence.comps) throw new IllegalArgumentException();
        }
        addTrack(t);
    }
    void addTrack(AnimationTrack t) {
        if (tracks == null) tracks = new AnimationTrack[2];
        if (nTracks == tracks.length) {
            AnimationTrack[] n = new AnimationTrack[nTracks * 2];
            System.arraycopy(tracks, 0, n, 0, nTracks);
            tracks = n;
        }
        tracks[nTracks++] = t;
    }
    public void removeAnimationTrack(AnimationTrack t) {
        for (int i = 0; i < nTracks; i++) if (tracks[i] == t) {
            System.arraycopy(tracks, i + 1, tracks, i, nTracks - i - 1);
            tracks[--nTracks] = null;
            return;
        }
    }
    public int getAnimationTrackCount() { return nTracks; }
    public AnimationTrack getAnimationTrack(int i) {
        if (i < 0 || i >= nTracks) throw new IndexOutOfBoundsException();
        return tracks[i];
    }

    /** May this kind of object have the property animated? */
    boolean animates(int property) { return false; }
    /** Number of components the property needs, 0 = any. */
    static int components(int p) {
        switch (p) {
            case AnimationTrack.AMBIENT_COLOR: case AnimationTrack.DIFFUSE_COLOR: case AnimationTrack.EMISSIVE_COLOR:
            case AnimationTrack.SPECULAR_COLOR: case AnimationTrack.TRANSLATION: return 3;
            case AnimationTrack.ORIENTATION: return 4;
            case AnimationTrack.COLOR: case AnimationTrack.CROP: case AnimationTrack.SCALE: case AnimationTrack.MORPH_WEIGHTS: return 0;
            default: return 1;
        }
    }
    /** Take over an animated value. */
    void set(int property, float[] v, int n) {}

    private static int clock;
    static synchronized int newStamp() { return ++clock; }

    public final int animate(int time) { return animateAll(time, newStamp()); }

    int animateAll(int time, int mark) {
        if (stamp == mark) return 0x7FFFFFFF;
        stamp = mark;
        int valid = nTracks == 0 ? 0x7FFFFFFF : animateThis(time);
        return animateRefs(time, mark, valid);
    }
    /** Animate what this object refers to; returns the smaller validity. */
    int animateRefs(int time, int mark, int valid) { return valid; }
    static int sub(Object3D o, int time, int mark, int valid) {
        if (o == null) return valid;
        int v = o.animateAll(time, mark);
        return v < valid ? v : valid;
    }

    private static float[] sum = new float[4], one = new float[4];

    /* The weighted contributions of all tracks of one property are added up. */
    private int animateThis(int time) {
        int valid = 0x7FFFFFFF;
        synchronized (Object3D.class) {
            for (int i = 0; i < nTracks; i++) {
                int p = tracks[i].property, n = tracks[i].sequence.comps;
                boolean first = true;
                for (int k = 0; k < i && first; k++) if (tracks[k].property == p) first = false;
                if (!first) continue;                   // done together with an earlier track
                if (sum.length < n) { sum = new float[n]; one = new float[n]; }
                for (int c = 0; c < n; c++) sum[c] = 0;
                float total = 0;
                for (int k = i; k < nTracks; k++) {
                    AnimationTrack t = tracks[k];
                    if (t.property != p) continue;
                    AnimationController a = t.controller;
                    if (a == null) continue;
                    if (time < a.start || (time >= a.end && a.start != a.end)) {
                        if (time < a.start && a.start - time < valid) valid = a.start - time;
                        continue;
                    }
                    if (a.end > time && a.end - time < valid && a.start != a.end) valid = a.end - time;
                    if (a.weight <= 0) continue;
                    int v = t.sequence.sample(a.position(time), one);
                    if (v > 0 && a.speed != 0) { float s = v / Math.abs(a.speed); v = s < 1 ? 1 : s > 1e9f ? 0x7FFFFFFF : (int) s; }
                    else if (a.speed == 0) v = 0x7FFFFFFF;
                    if (v < valid) valid = v;
                    for (int c = 0; c < n; c++) sum[c] += one[c] * a.weight;
                    total += a.weight;
                }
                if (total > 0) set(p, sum, n);
            }
        }
        return valid;
    }

    public int getReferences(Object3D[] refs) {
        int n = refs(null);
        if (refs != null) {
            if (refs.length < n) throw new IllegalArgumentException();
            refs(refs);
        }
        return n;
    }
    /** Number of references; they are stored in r unless it is null. */
    int refs(Object3D[] r) {
        if (r != null) for (int i = 0; i < nTracks; i++) r[i] = tracks[i];
        return nTracks;
    }
    static int ref(Object3D[] r, int n, Object3D o) {
        if (o == null) return n;
        if (r != null) r[n] = o;
        return n + 1;
    }

    public Object3D find(int id) { return find(id, newStamp()); }
    private Object3D find(int id, int mark) {
        if (stamp == mark) return null;
        stamp = mark;
        if (userID == id) return this;
        int n = refs(null);
        if (n == 0) return null;
        Object3D[] r = new Object3D[n];
        refs(r);
        for (int i = 0; i < n; i++) {
            Object3D o = r[i].find(id, mark);
            if (o != null) return o;
        }
        return null;
    }

    public final Object3D duplicate() {
        Object3D o = copy();
        fix(this, o);
        return o;
    }
    /** A new object with the same contents; nodes copy their descendants. */
    abstract Object3D copy();
    void base(Object3D o) { baseOf3D(o); }
    void baseOf3D(Object3D o) {
        o.userID = userID;
        o.userObject = userObject;
        o.nTracks = nTracks;
        if (nTracks > 0) { o.tracks = new AnimationTrack[nTracks]; System.arraycopy(tracks, 0, o.tracks, 0, nTracks); }
    }
    /* References between nodes of the duplicated tree (bones, alignment, active camera) must point into the copy. */
    private static void fix(Object3D from, Object3D to) {
        if (!(from instanceof Node)) return;
        java.util.Hashtable map = new java.util.Hashtable();
        pair((Node) from, (Node) to, map);
        for (java.util.Enumeration e = map.elements(); e.hasMoreElements(); ) ((Node) e.nextElement()).remap(map);
    }
    private static void pair(Node a, Node b, java.util.Hashtable map) {
        map.put(a, b);
        if (a instanceof SkinnedMesh) pair(((SkinnedMesh) a).skeleton, ((SkinnedMesh) b).skeleton, map);
        if (a instanceof Group) for (int i = 0; i < ((Group) a).n; i++) pair(((Group) a).child[i], ((Group) b).child[i], map);
    }
}
