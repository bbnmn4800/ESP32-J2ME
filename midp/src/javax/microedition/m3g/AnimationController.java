package javax.microedition.m3g;

public class AnimationController extends Object3D {
    float speed = 1, weight = 1;
    int start, end;                         // both 0: always active
    private int refWorld;
    private float refSeq;

    public AnimationController() {}
    public void setActiveInterval(int s, int e) { if (s > e) throw new IllegalArgumentException(); start = s; end = e; }
    public int getActiveIntervalStart() { return start; }
    public int getActiveIntervalEnd() { return end; }
    public void setSpeed(float s, int worldTime) { refSeq = position(worldTime); refWorld = worldTime; speed = s; }
    public float getSpeed() { return speed; }
    public void setPosition(float seq, int worldTime) { refSeq = seq; refWorld = worldTime; }
    public float getPosition(int worldTime) { return position(worldTime); }
    float position(int t) { return refSeq + speed * (t - refWorld); }
    public int getRefWorldTime() { return refWorld; }
    public void setWeight(float w) { if (w < 0) throw new IllegalArgumentException(); weight = w; }
    public float getWeight() { return weight; }
    void init(float s, float w, int a, int b, float seq, int world) { speed = s; weight = w; start = a; end = b; refSeq = seq; refWorld = world; }
    Object3D copy() {
        AnimationController c = new AnimationController();
        base(c);
        c.init(speed, weight, start, end, refSeq, refWorld);
        return c;
    }
}
