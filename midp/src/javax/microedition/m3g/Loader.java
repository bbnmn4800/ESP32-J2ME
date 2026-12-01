package javax.microedition.m3g;

import board.M3g;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.io.InputStream;

/* The .m3g file format (and PNG files, as an Image2D). */
public class Loader {
    private Loader() {}

    public static Object3D[] load(String name) throws IOException {
        if (name == null) throw new NullPointerException();
        return new Reader(null).file(read(name), 0, name);
    }
    public static Object3D[] load(byte[] data, int offset) throws IOException {
        if (data == null) throw new NullPointerException();
        if (offset < 0 || offset >= data.length) throw new IndexOutOfBoundsException();
        return new Reader(null).file(data, offset, null);
    }
    private static byte[] read(String name) throws IOException {
        InputStream in = Loader.class.getResourceAsStream(name);
        if (in == null) throw new IOException("not found: " + name);
        byte[] b = in.readAllBytes();
        in.close();
        return b;
    }

    private static final class Reader {
        private static final byte[] ID = { (byte) 0xAB, 'J', 'S', 'R', '1', '8', '4', (byte) 0xBB, 13, 10, 26, 10 };
        private final Reader outer;
        private String path;
        private byte[] d;
        private int p, end;
        private Object3D[] obj = new Object3D[64];
        private boolean[] used = new boolean[64];       // referred to by another object
        private int n = 2;                              // object 0 = null, 1 = the header

        Reader(Reader o) { outer = o; }

        Object3D[] file(byte[] b, int off, String name) throws IOException {
            path = name;
            for (Reader r = outer; r != null; r = r.outer) if (name != null && name.equals(r.path)) throw new IOException("recursive reference");
            if (b.length - off >= 8 && (b[off] & 0xFF) == 0x89 && b[off + 1] == 'P') return new Object3D[] { png(b, off) };
            if (b.length - off < ID.length) throw new IOException("not an M3G file");
            for (int i = 0; i < ID.length; i++) if (b[off + i] != ID[i]) throw new IOException("not an M3G file");
            try {
                int at = off + ID.length;
                boolean first = true;
                int total = b.length;
                while (at + 13 <= total) {
                    int scheme = b[at] & 0xFF, len = le(b, at + 1), size = le(b, at + 5);
                    if (len < 13 || len > b.length - at) throw new IOException("bad section");
                    if (scheme == 0) { d = b; p = at + 9; end = at + len - 4; }
                    else if (scheme == 1) {
                        d = M3g.inflate(b, at + 9, len - 13, size);
                        if (d == null) throw new IOException("bad compressed section");
                        p = 0; end = size;
                    }
                    else throw new IOException("compression " + scheme);
                    if (first) {
                        int h = section(true);
                        if (h > 0) total = Math.min(total, off + h);
                        first = false;
                    }
                    else section(false);
                    at += len;
                }
            }
            catch (IndexOutOfBoundsException e) { throw new IOException("bad file: " + e); }
            catch (IllegalArgumentException e) { throw new IOException("bad file: " + e); }
            catch (ClassCastException e) { throw new IOException("bad reference: " + e); }
            catch (NullPointerException e) { throw new IOException("missing reference"); }
            int k = 0;
            for (int i = 2; i < n; i++) if (obj[i] != null && !used[i]) k++;
            Object3D[] r = new Object3D[k];
            k = 0;
            for (int i = 2; i < n; i++) if (obj[i] != null && !used[i]) r[k++] = obj[i];
            return r;
        }
        private static Image2D png(byte[] b, int off) throws IOException {
            javax.microedition.lcdui.Image im = javax.microedition.lcdui.Image.createImage(b, off, b.length - off);
            int type = b.length - off > 25 ? b[off + 25] : 2;
            boolean alpha = type == 4 || type == 6;
            for (int i = off + 33; !alpha && i + 8 < b.length && i < off + 4096; i++)          // a tRNS chunk
                if (b[i] == 't' && b[i + 1] == 'R' && b[i + 2] == 'N' && b[i + 3] == 'S') alpha = true;
            return new Image2D(alpha ? Image2D.RGBA : Image2D.RGB, im);
        }
        private static int le(byte[] b, int i) { return (b[i] & 255) | (b[i + 1] & 255) << 8 | (b[i + 2] & 255) << 16 | b[i + 3] << 24; }

        private int section(boolean header) throws IOException {
            int size = 0;
            while (p < end) {
                int type = u8(), len = i32(), stop = p + len;
                if (len < 0 || stop > end) throw new IOException("bad object");
                if (header) {
                    if (type != 0) throw new IOException("no header");
                    p += 3;                                 // version, external references
                    size = i32();
                }
                else {
                    Object3D o = type == 255 ? external(len) : object(type);
                    if (n == obj.length) {
                        Object3D[] a = new Object3D[2 * n]; boolean[] u = new boolean[2 * n];
                        System.arraycopy(obj, 0, a, 0, n); System.arraycopy(used, 0, u, 0, n);
                        obj = a; used = u;
                    }
                    obj[n++] = o;
                }
                p = stop;
            }
            return size;
        }
        private Object3D external(int len) throws IOException {
            int l = len;
            while (l > 0 && d[p + l - 1] == 0) l--;
            String uri = new String(d, p, l);
            if (!uri.startsWith("/") && path != null) uri = path.substring(0, path.lastIndexOf('/') + 1) + uri;
            else if (!uri.startsWith("/")) uri = "/" + uri;
            Object3D[] r = new Reader(this).file(read(uri), 0, uri);
            return r.length == 0 ? null : r[0];
        }

        private int u8() { return d[p++] & 255; }
        private boolean bool() { return d[p++] != 0; }
        private int u16() { p += 2; return (d[p - 2] & 255) | (d[p - 1] & 255) << 8; }
        private int i32() { p += 4; return le(d, p - 4); }
        private float f32() { return Float.intBitsToFloat(i32()); }
        private int rgb() { p += 3; return (d[p - 3] & 255) << 16 | (d[p - 2] & 255) << 8 | (d[p - 1] & 255); }
        private int rgba() { int c = rgb(); return c | d[p++] << 24; }
        private float[] v3() { return new float[] { f32(), f32(), f32() }; }
        private byte[] bytes(int l) { byte[] b = new byte[l]; System.arraycopy(d, p, b, 0, l); p += l; return b; }
        private int count(int each) throws IOException {
            int c = i32();
            if (c < 0 || (long) c * each > end - p) throw new IOException("bad count");
            return c;
        }
        private Object3D ref() throws IOException {
            int i = i32();
            if (i == 0) return null;
            if (i < 2 || i >= n) throw new IOException("bad reference " + i);
            used[i] = true;
            return obj[i];
        }

        private void object3D(Object3D o) throws IOException {
            o.userID = i32();
            for (int k = count(4); k > 0; k--) o.addTrack((AnimationTrack) ref());
            int k = count(8);
            if (k > 0) {
                java.util.Hashtable h = new java.util.Hashtable();
                for (; k > 0; k--) { Integer id = new Integer(i32()); h.put(id, bytes(count(1))); }
                o.userObject = h;
            }
        }
        private void transformable(Transformable o) throws IOException {
            object3D(o);
            if (bool()) {
                float[] t = v3(), s = v3();
                float a = f32(), x = f32(), y = f32(), z = f32();
                o.setTranslation(t[0], t[1], t[2]);
                o.setScale(s[0], s[1], s[2]);
                if (x != 0 || y != 0 || z != 0) o.setOrientation(a, x, y, z);
            }
            if (bool()) {
                float[] m = new float[16];
                for (int k = 0; k < 16; k++) m[k] = f32();
                o.generic = m;
                o.changed();
            }
        }
        private void node(Node o) throws IOException {
            transformable(o);
            o.rendering = bool();
            o.picking = bool();
            o.alpha = u8() / 255f;
            o.scope = i32();
            if (bool()) {
                int z = u8(), y = u8();
                Node zr = (Node) ref(), yr = (Node) ref();
                o.setAlignment(zr, z, yr, y);
            }
        }
        private void group(Group g) throws IOException {
            node(g);
            for (int k = count(4); k > 0; k--) g.addChild((Node) ref());
        }

        /* Mesh and its subclasses: the node part comes first in the file, before the constructor's arguments. */
        private Object3D mesh(int type) throws IOException {
            Group tmp = new Group();
            node(tmp);
            VertexBuffer vb = (VertexBuffer) ref();
            int k = count(8);
            IndexBuffer[] ib = new IndexBuffer[k];
            Appearance[] ap = new Appearance[k];
            for (int i = 0; i < k; i++) { ib[i] = (IndexBuffer) ref(); ap[i] = (Appearance) ref(); }
            Mesh m;
            if (type == 14) m = new Mesh(vb, ib, ap);
            else if (type == 15) {
                k = count(8);
                VertexBuffer[] t = new VertexBuffer[k];
                float[] w = new float[k];
                for (int i = 0; i < k; i++) { t[i] = (VertexBuffer) ref(); w[i] = f32(); }
                MorphingMesh mm = new MorphingMesh(vb, t, ib, ap);
                mm.setWeights(w);
                m = mm;
            }
            else {
                SkinnedMesh sm = new SkinnedMesh(vb, ib, ap, (Group) ref());
                tmp.base0(sm);                              // (before the bones: their rest positions depend on it)
                for (k = count(16); k > 0; k--) {
                    Node b = (Node) ref();
                    int first = i32(), num = i32(), weight = i32();
                    sm.addTransform(b, weight, first, num);
                }
                return sm;
            }
            tmp.base0(m);
            return m;
        }

        private Object3D object(int type) throws IOException {
            switch (type) {
                case 1: {
                    AnimationController o = new AnimationController();
                    object3D(o);
                    float speed = f32(), weight = f32();
                    int a = i32(), b = i32();
                    float seq = f32();
                    o.init(speed, weight, a, b, seq, i32());
                    return o;
                }
                case 2: {
                    Group tmp = new Group();
                    object3D(tmp);
                    KeyframeSequence s = (KeyframeSequence) ref();
                    AnimationController c = (AnimationController) ref();
                    AnimationTrack t = new AnimationTrack(s, i32());
                    tmp.baseObject(t);
                    t.setController(c);
                    return t;
                }
                case 3: {
                    Appearance o = new Appearance();
                    object3D(o);
                    o.setLayer(d[p++]);
                    o.comp = (CompositingMode) ref();
                    o.fog = (Fog) ref();
                    o.poly = (PolygonMode) ref();
                    o.material = (Material) ref();
                    int k = count(4);
                    for (int i = 0; i < k; i++) { Texture2D t = (Texture2D) ref(); if (i < 2) o.setTexture(i, t); }
                    return o;
                }
                case 4: {
                    Background o = new Background();
                    object3D(o);
                    o.color = rgba();
                    o.setImage((Image2D) ref());
                    int x = u8(), y = u8();
                    o.setImageMode(x, y);
                    o.cropX = i32(); o.cropY = i32(); o.cropW = i32(); o.cropH = i32();
                    o.depthClear = bool();
                    o.colorClear = bool();
                    return o;
                }
                case 5: {
                    Camera o = new Camera();
                    node(o);
                    int t = u8();
                    if (t == Camera.GENERIC) {
                        Transform m = new Transform();
                        for (int k = 0; k < 16; k++) m.m[k] = f32();
                        o.setGeneric(m);
                    }
                    else { float a = f32(), b = f32(), c = f32(), e = f32(); o.set(t, a, b, c, e); }
                    return o;
                }
                case 6: {
                    CompositingMode o = new CompositingMode();
                    object3D(o);
                    o.depthTest = bool(); o.depthWrite = bool(); o.colorWrite = bool(); o.alphaWrite = bool();
                    o.setBlending(u8());
                    int t = u8();
                    o.threshold = t; o.thresholdF = t / 255f;
                    o.factor = f32(); o.units = f32();
                    return o;
                }
                case 7: {
                    Fog o = new Fog();
                    object3D(o);
                    o.color = rgb();
                    o.setMode(u8());
                    if (o.mode == Fog.EXPONENTIAL) o.density = f32();
                    else { o.near = f32(); o.far = f32(); }
                    return o;
                }
                case 8: {
                    PolygonMode o = new PolygonMode();
                    object3D(o);
                    o.setCulling(u8()); o.setShading(u8()); o.setWinding(u8());
                    o.twoSided = bool(); o.localCamera = bool(); o.perspective = bool();
                    return o;
                }
                case 9: { Group o = new Group(); group(o); return o; }
                case 10: {
                    Group tmp = new Group();
                    object3D(tmp);
                    int format = u8();
                    boolean mutable = bool();
                    int w = i32(), h = i32();
                    Image2D o;
                    if (mutable) o = new Image2D(format, w, h);
                    else {
                        byte[] pal = bytes(count(1)), px = bytes(count(1));
                        o = Image2D.load(format, w, h, px, pal);
                    }
                    tmp.baseObject(o);
                    return o;
                }
                case 11: {
                    Group tmp = new Group();
                    object3D(tmp);
                    int enc = u8();
                    TriangleStripArray o;
                    if (enc < 128) {
                        int first = enc == 0 ? i32() : enc == 1 ? u8() : u16();
                        o = new TriangleStripArray(first, ints());
                    }
                    else {
                        int k = count(enc == 128 ? 4 : enc == 129 ? 1 : 2);
                        int[] idx = new int[k];
                        for (int i = 0; i < k; i++) idx[i] = enc == 128 ? i32() : enc == 129 ? u8() : u16();
                        o = new TriangleStripArray(idx, ints());
                    }
                    tmp.baseObject(o);
                    return o;
                }
                case 12: {
                    Light o = new Light();
                    node(o);
                    o.a0 = f32(); o.a1 = f32(); o.a2 = f32();
                    o.color = rgb();
                    o.setMode(u8());
                    o.intensity = f32(); o.spotAngle = f32(); o.spotExponent = f32();
                    return o;
                }
                case 13: {
                    Material o = new Material();
                    object3D(o);
                    o.ambient = rgb(); o.diffuse = rgba(); o.emissive = rgb(); o.specular = rgb();
                    o.shininess = f32(); o.tracking = bool();
                    return o;
                }
                case 14: case 15: case 16: return mesh(type);
                case 17: {
                    Group tmp = new Group();
                    transformable(tmp);
                    Texture2D o = new Texture2D((Image2D) ref());
                    tmp.base1(o);
                    o.color = rgb();
                    o.setBlending(u8());
                    int s = u8(), t = u8();
                    o.setWrapping(s, t);
                    int l = u8(), i = u8();
                    o.setFiltering(l, i);
                    return o;
                }
                case 18: {
                    Group tmp = new Group();
                    node(tmp);
                    Image2D i = (Image2D) ref();
                    Appearance a = (Appearance) ref();
                    Sprite3D o = new Sprite3D(bool(), i, a);
                    tmp.base0(o);
                    int x = i32(), y = i32(), w = i32(), h = i32();
                    o.setCrop(x, y, w, h);
                    return o;
                }
                case 19: {
                    Group tmp = new Group();
                    object3D(tmp);
                    int interp = u8(), repeat = u8(), enc = u8(), dur = i32(), first = i32(), last = i32(), comps = i32(), keys = i32();
                    if (keys < 1 || comps < 1 || (long) keys * comps > end - p) throw new IOException("bad keyframes");
                    KeyframeSequence o = new KeyframeSequence(keys, comps, interp);
                    float[] v = new float[comps], bias = null, scale = null;
                    if (enc != 0) {
                        bias = new float[comps]; scale = new float[comps];
                        for (int k = 0; k < comps; k++) bias[k] = f32();
                        for (int k = 0; k < comps; k++) scale[k] = f32();
                    }
                    for (int i = 0; i < keys; i++) {
                        int t = i32();
                        for (int k = 0; k < comps; k++)
                            v[k] = enc == 0 ? f32() : enc == 1 ? u8() / 255f * scale[k] + bias[k] : u16() / 65535f * scale[k] + bias[k];
                        o.setKeyframe(i, t, v);
                    }
                    o.setRepeatMode(repeat);
                    o.setDuration(dur);
                    o.setValidRange(first, last);
                    tmp.baseObject(o);
                    return o;
                }
                case 20: {
                    Group tmp = new Group();
                    object3D(tmp);
                    int size = u8(), comps = u8(), enc = u8(), cnt = u16();
                    VertexArray o = new VertexArray(cnt, comps, size);
                    int[] prev = new int[comps];
                    if (size == 1) {
                        byte[] t = o.b;
                        if (enc == 0) System.arraycopy(d, p, t, 0, t.length);
                        else for (int i = 0, k = 0; i < cnt; i++) for (int c = 0; c < comps; c++, k++) t[k] = (byte) (prev[c] += d[p++]);
                    }
                    else {
                        short[] t = o.s;
                        for (int i = 0, k = 0; i < cnt; i++) for (int c = 0; c < comps; c++, k++)
                            t[k] = enc == 0 ? (short) u16() : (short) (prev[c] += (short) u16());
                    }
                    tmp.baseObject(o);
                    return o;
                }
                case 21: {
                    VertexBuffer o = new VertexBuffer();
                    object3D(o);
                    o.color = rgba();
                    VertexArray pos = (VertexArray) ref();
                    float[] b = v3();
                    float s = f32();
                    o.setPositions(pos, s, b);
                    o.setNormals((VertexArray) ref());
                    o.setColors((VertexArray) ref());
                    int k = count(20);
                    for (int i = 0; i < k; i++) {
                        VertexArray t = (VertexArray) ref();
                        float[] tb = v3();
                        float ts = f32();
                        if (i < 2) o.setTexCoords(i, t, ts, tb);
                    }
                    return o;
                }
                case 22: {
                    World o = new World();
                    group(o);
                    o.camera = (Camera) ref();
                    o.background = (Background) ref();
                    return o;
                }
            }
            throw new IOException("object type " + type);
        }
        private int[] ints() throws IOException {
            int k = count(4);
            int[] r = new int[k];
            for (int i = 0; i < k; i++) r[i] = i32();
            return r;
        }
    }
}
