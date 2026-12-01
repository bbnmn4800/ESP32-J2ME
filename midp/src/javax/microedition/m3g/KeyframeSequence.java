package javax.microedition.m3g;

import board.M3g;

public class KeyframeSequence extends Object3D {
    public static final int LINEAR = 176, SLERP = 177, SPLINE = 178, SQUAD = 179, STEP = 180;
    public static final int CONSTANT = 192, LOOP = 193;

    final int comps, interpolation;
    final int[] times;
    final float[] values;
    private int repeat = CONSTANT, duration, first, last;

    public KeyframeSequence(int numKeyframes, int numComponents, int interpolation) {
        if (numKeyframes < 1 || numComponents < 1) throw new IllegalArgumentException();
        if (interpolation < LINEAR || interpolation > STEP) throw new IllegalArgumentException();
        if ((interpolation == SLERP || interpolation == SQUAD) && numComponents != 4) throw new IllegalArgumentException();
        comps = numComponents;
        this.interpolation = interpolation;
        times = new int[numKeyframes];
        values = new float[numKeyframes * numComponents];
        last = numKeyframes - 1;
    }
    public void setKeyframe(int i, int time, float[] v) {
        if (i < 0 || i >= times.length) throw new IndexOutOfBoundsException();
        if (v.length < comps || time < 0) throw new IllegalArgumentException();
        times[i] = time;
        int o = i * comps;
        System.arraycopy(v, 0, values, o, comps);
        if (interpolation == SLERP || interpolation == SQUAD) {
            float l = 0;
            for (int k = 0; k < 4; k++) l += v[k] * v[k];
            if (l > 0) { l = 1 / (float) Math.sqrt(l); for (int k = 0; k < 4; k++) values[o + k] *= l; }
        }
    }
    public int getKeyframe(int i, float[] v) {
        if (i < 0 || i >= times.length) throw new IndexOutOfBoundsException();
        if (v != null) {
            if (v.length < comps) throw new IllegalArgumentException();
            System.arraycopy(values, i * comps, v, 0, comps);
        }
        return times[i];
    }
    public int getKeyframeCount() { return times.length; }
    public int getComponentCount() { return comps; }
    public int getInterpolationType() { return interpolation; }
    public void setRepeatMode(int m) { if (m != CONSTANT && m != LOOP) throw new IllegalArgumentException(); repeat = m; }
    public int getRepeatMode() { return repeat; }
    public void setDuration(int d) { if (d <= 0) throw new IllegalArgumentException(); duration = d; }
    public int getDuration() { return duration; }
    public void setValidRange(int f, int l) {
        if (f < 0 || f >= times.length || l < 0 || l >= times.length) throw new IndexOutOfBoundsException();
        first = f; last = l;
    }
    public int getValidRangeFirst() { return first; }
    public int getValidRangeLast() { return last; }

    private int next(int i) { return i == last ? first : i + 1 == times.length ? 0 : i + 1; }
    private int prev(int i) { return i == first ? last : i == 0 ? times.length - 1 : i - 1; }

    /** Value at sequence time t; returns how long (sequence time) it stays valid: 1 if it changes all the time. */
    int sample(float t, float[] out) {
        int tf = times[first], tl = times[last];
        if (repeat == LOOP && duration > 0) {
            t = t % duration;
            if (t < 0) t += duration;
            if (t < tf) t += duration;                      // between the last keyframe and the first of the next round
        }
        else {
            if (t < tf) { System.arraycopy(values, first * comps, out, 0, comps); float d = tf - t; return d < 1 ? 1 : (int) d; }
            if (t >= tl) { System.arraycopy(values, last * comps, out, 0, comps); return 0x7FFFFFFF; }
        }
        /* the segment a -> b that t is in (keyframe times grow from first to last, cyclically) */
        int a = first, b;
        while (a != last && times[b = next(a)] <= t) a = b;
        b = next(a);
        float len = a == last ? duration - times[a] + times[b] : times[b] - times[a];
        float s = len > 0 ? (t - times[a]) / len : 0;
        int ia = a * comps, ib = b * comps;
        if (first == last) { System.arraycopy(values, ia, out, 0, comps); return 0x7FFFFFFF; }
        switch (interpolation) {
            case STEP: {
                System.arraycopy(values, ia, out, 0, comps);
                float d = len - (t - times[a]);
                return d < 1 ? 1 : (int) d;
            }
            case LINEAR:
                for (int k = 0; k < comps; k++) { float v = values[ia + k]; out[k] = v + (values[ib + k] - v) * s; }
                break;
            case SLERP: M3g.slerp(out, values, ia, values, ib, s); break;
            case SPLINE: {
                float s2 = s * s, s3 = s2 * s;
                float h1 = 2 * s3 - 3 * s2 + 1, h2 = 3 * s2 - 2 * s3, h3 = s3 - 2 * s2 + s, h4 = s3 - s2;
                int p = prev(a) * comps, n = next(b) * comps;
                float la = step(prev(a), a), lb = step(b, next(b));
                boolean endA = repeat == CONSTANT && a == first, endB = repeat == CONSTANT && b == last;
                /* tangents, with a factor for uneven keyframe times */
                float fa = len + la > 0 ? 2 * len / (len + la) : 1, fb = len + lb > 0 ? 2 * len / (len + lb) : 1;
                for (int k = 0; k < comps; k++) {
                    float va = values[ia + k], vb = values[ib + k];
                    float ta = endA ? 0 : 0.5f * (vb - values[p + k]) * fa;
                    float tb = endB ? 0 : 0.5f * (values[n + k] - va) * fb;
                    out[k] = h1 * va + h2 * vb + h3 * ta + h4 * tb;
                }
                break;
            }
            default: {                                      // SQUAD
                float[] t1 = new float[4], t2 = new float[4], x = new float[8];
                boolean endA = repeat == CONSTANT && a == first, endB = repeat == CONSTANT && b == last;
                inner(x, 0, endA ? a : prev(a), a, b);
                inner(x, 4, a, b, endB ? b : next(b));
                M3g.slerp(t1, values, ia, values, ib, s);
                M3g.slerp(t2, x, 0, x, 4, s);
                M3g.slerp(out, t1, 0, t2, 0, 2 * s * (1 - s));
            }
        }
        return 1;
    }
    private float step(int i, int j) { int d = times[j] - times[i]; return d < 0 ? d + duration : d; }
    /* SQUAD's inner quadrangle point of keyframe q */
    private void inner(float[] o, int oi, int p, int q, int n) {
        float[] e = new float[8];
        M3g.logDiff(e, 0, values, q * 4, values, p * 4);
        M3g.logDiff(e, 4, values, q * 4, values, n * 4);
        for (int k = 0; k < 4; k++) e[k] = -(e[k] + e[4 + k]) / 4;
        M3g.expMul(o, oi, values, q * 4, e, 0);
    }
    Object3D copy() {
        KeyframeSequence k = new KeyframeSequence(times.length, comps, interpolation);
        base(k);
        System.arraycopy(times, 0, k.times, 0, times.length);
        System.arraycopy(values, 0, k.values, 0, values.length);
        k.repeat = repeat; k.duration = duration; k.first = first; k.last = last;
        return k;
    }
}
