package javax.microedition.m3g;

import board.M3g;
import java.util.Hashtable;

public class Graphics3D {
    public static final int ANTIALIAS = 2, DITHER = 4, TRUE_COLOR = 8, OVERWRITE = 16;

    private static Graphics3D instance;
    public static synchronized Graphics3D getInstance() {
        if (instance == null) instance = new Graphics3D();
        return instance;
    }
    private Graphics3D() {}

    /* target */
    private Object target;
    private Image2D targetImage;
    private byte[] buf;
    private boolean depth;
    private int hints, bufW, bufH, ox, oy;          // ox, oy: origin of the target in the buffer
    private int vx, vy, vw, vh;                     // viewport, relative to the origin
    private final float[] range = { 0, 1 };

    /* camera and lights */
    private Camera camera;
    private final float[] view = new float[16];     // world -> camera
    private final float[] camWorld = new float[16]; // as set by setCamera
    private Light[] light = new Light[8];
    private float[][] lightM = new float[8][];      // light -> world
    private int nLights;

    /* parameters of the native calls */
    private final int[] st = new int[M3g.ST_LEN];
    private final float[] f = new float[M3g.F_LEN];
    private final Object[] o = new Object[M3g.O_LEN];
    private final float[] rect = new float[9], t16 = new float[16], mv = new float[16];
    private static final Appearance DEF_APP = new Appearance();
    private static final CompositingMode DEF_COMP = new CompositingMode();
    private static final PolygonMode DEF_POLY = new PolygonMode();

    /* ---- target ---- */
    public void bindTarget(Object t) { bindTarget(t, true, 0); }
    public void bindTarget(Object t, boolean depthBuffer, int h) {
        if (t == null) throw new NullPointerException();
        if (target != null) throw new IllegalStateException("a target is bound");
        if ((h & ~(ANTIALIAS | DITHER | TRUE_COLOR | OVERWRITE)) != 0) throw new IllegalArgumentException();
        int cx, cy, cw, ch;
        if (t instanceof javax.microedition.lcdui.Graphics) {
            javax.microedition.lcdui.Graphics g = (javax.microedition.lcdui.Graphics) t;
            int[] s = g.__state();
            buf = g.__pixels();
            bufW = s[0]; bufH = s[1];
            ox = s[6]; oy = s[7];
            cx = s[2]; cy = s[3]; cw = s[4]; ch = s[5];
            targetImage = null;
        }
        else if (t instanceof Image2D) {
            Image2D i = (Image2D) t;
            if (!i.mutable || (i.format != Image2D.RGB && i.format != Image2D.RGBA)) throw new IllegalArgumentException();
            buf = i.toScreen();
            bufW = i.w; bufH = i.h;
            ox = oy = cx = cy = 0; cw = i.w; ch = i.h;
            targetImage = i;
        }
        else throw new IllegalArgumentException();
        target = t;
        depth = depthBuffer;
        hints = h;
        M3g.target(buf, bufW, bufH, cx, cy, cx + cw, cy + ch, depth);
        vx = cx - ox; vy = cy - oy; vw = cw; vh = ch;
        applyViewport();
    }
    public void releaseTarget() {
        if (target == null) return;
        M3g.finish(true);
        for (int i = 0; i < nLive; i++) live[i] = null;
        nLive = 0;
        if (targetImage != null) targetImage.fromScreen(buf);
        target = null; targetImage = null; buf = null;
        for (int i = 0; i < o.length; i++) o[i] = null;
    }
    public Object getTarget() { return target; }
    public int getHints() { return hints; }
    public boolean isDepthBufferEnabled() { return depth; }

    public void setViewport(int x, int y, int w, int h) {
        if (w <= 0 || h <= 0 || w > 2048 || h > 2048) throw new IllegalArgumentException();
        vx = x; vy = y; vw = w; vh = h;
        if (target != null) applyViewport();
    }
    private void applyViewport() { M3g.viewport(vx + ox, vy + oy, vw, vh, range); }
    public int getViewportX() { return vx; }
    public int getViewportY() { return vy; }
    public int getViewportWidth() { return vw; }
    public int getViewportHeight() { return vh; }
    public void setDepthRange(float near, float far) {
        if (near < 0 || near > 1 || far < 0 || far > 1) throw new IllegalArgumentException();
        range[0] = near; range[1] = far;
        if (target != null) applyViewport();
    }
    public float getDepthRangeNear() { return range[0]; }
    public float getDepthRangeFar() { return range[1]; }

    public static final Hashtable getProperties() {
        Hashtable h = new Hashtable();
        h.put("supportAntialiasing", Boolean.FALSE);
        h.put("supportTrueColor", Boolean.FALSE);
        h.put("supportDithering", Boolean.FALSE);
        h.put("supportMipmapping", Boolean.FALSE);
        h.put("supportPerspectiveCorrection", Boolean.TRUE);
        h.put("supportLocalCameraLighting", Boolean.TRUE);
        h.put("maxLights", new Integer(M3g.MAX_LIGHTS));
        h.put("maxViewportWidth", new Integer(2048));
        h.put("maxViewportHeight", new Integer(2048));
        h.put("maxViewportDimension", new Integer(2048));
        h.put("maxTextureDimension", new Integer(1024));
        h.put("maxSpriteCropDimension", new Integer(1024));
        h.put("maxTransformsPerVertex", new Integer(255));
        h.put("numTextureUnits", new Integer(2));
        h.put("m3gVersion", "1.1");
        return h;
    }

    /* ---- camera, lights ---- */
    public void setCamera(Camera c, Transform t) {
        if (c != null) {
            if (t == null) Transform.identity(view);
            else if (!M3g.invert(view, t.m)) throw new ArithmeticException("singular");
            if (t == null) Transform.identity(camWorld); else System.arraycopy(t.m, 0, camWorld, 0, 16);
        }
        camera = c;
    }
    public Camera getCamera(Transform t) {
        if (t != null && camera != null) System.arraycopy(camWorld, 0, t.m, 0, 16);
        return camera;
    }
    public int addLight(Light l, Transform t) {
        if (l == null) throw new NullPointerException();
        if (nLights == light.length) {
            Light[] a = new Light[2 * nLights]; float[][] b = new float[2 * nLights][];
            System.arraycopy(light, 0, a, 0, nLights); System.arraycopy(lightM, 0, b, 0, nLights);
            light = a; lightM = b;
        }
        setLight0(nLights, l, t);
        return nLights++;
    }
    public void setLight(int i, Light l, Transform t) {
        if (i < 0 || i >= nLights) throw new IndexOutOfBoundsException();
        setLight0(i, l, t);
    }
    private void setLight0(int i, Light l, Transform t) {
        light[i] = l;
        if (lightM[i] == null) lightM[i] = new float[16];
        if (t == null) Transform.identity(lightM[i]); else System.arraycopy(t.m, 0, lightM[i], 0, 16);
    }
    public void resetLights() { nLights = 0; }
    public int getLightCount() { return nLights; }
    public Light getLight(int i, Transform t) {
        if (i < 0 || i >= nLights) throw new IndexOutOfBoundsException();
        if (t != null) System.arraycopy(lightM[i], 0, t.m, 0, 16);
        return light[i];
    }

    /* ---- clear ---- */
    private void bound() { if (target == null) throw new IllegalStateException("no target"); }

    public void clear(Background b) { bound(); clear0(b); }
    private void clear0(Background b) {
        int x = vx + ox, y = vy + oy;
        M3g.clear(x, y, x + vw, y + vh, b == null || b.colorClear, b == null ? 0 : b.color & 0xFFFFFF, depth && (b == null || b.depthClear));
        if (b != null && b.colorClear && b.image != null && b.cropW > 0 && b.cropH > 0) backgroundImage(b);
    }
    private void backgroundImage(Background b) {
        Image2D im = b.image, tx = im.texture();
        st[M3g.FLAGS] = M3g.COLOR_WRITE;
        st[M3g.BLEND] = 4; st[M3g.ALPHA_THR] = 0; st[M3g.FOG] = 0; st[M3g.DEF_COLOR] = -1; st[M3g.N_TEX] = 1;
        f[M3g.F_DEPTH] = f[M3g.F_DEPTH + 1] = 0; f[M3g.F_ALPHA] = 1;
        texture(0, tx, 4, 0, true, true);
        float sx = (float) vw / b.cropW, sy = (float) vh / b.cropH;
        /* the copies of the image that the crop rectangle touches */
        int x0 = b.modeX == Background.REPEAT ? floor(b.cropX, im.w) : 0, x1 = b.modeX == Background.REPEAT ? floor(b.cropX + b.cropW - 1, im.w) : 0;
        int y0 = b.modeY == Background.REPEAT ? floor(b.cropY, im.h) : 0, y1 = b.modeY == Background.REPEAT ? floor(b.cropY + b.cropH - 1, im.h) : 0;
        for (int j = y0; j <= y1; j++) for (int i = x0; i <= x1; i++) {
            int l = Math.max(i * im.w, b.cropX), r = Math.min((i + 1) * im.w, b.cropX + b.cropW);
            int t = Math.max(j * im.h, b.cropY), u = Math.min((j + 1) * im.h, b.cropY + b.cropH);
            if (l >= r || t >= u) continue;
            rect[0] = vx + ox + (l - b.cropX) * sx; rect[1] = vy + oy + (t - b.cropY) * sy;
            rect[2] = vx + ox + (r - b.cropX) * sx; rect[3] = vy + oy + (u - b.cropY) * sy;
            rect[4] = 1;
            rect[5] = l - i * im.w; rect[6] = t - j * im.h; rect[7] = r - i * im.w; rect[8] = u - j * im.h;
            M3g.rect(st, f, rect, o);
        }
    }
    private static int floor(int a, int b) { return a >= 0 ? a / b : -((b - 1 - a) / b); }

    /* ---- render ---- */
    public void render(World w) {
        if (w == null) throw new NullPointerException();
        bound();
        Camera c = w.camera;
        if (c == null || c.root() != w) throw new IllegalStateException("no active camera in this world");
        c.to(w, camWorld);
        if (!M3g.invert(view, camWorld)) throw new ArithmeticException("singular");
        camera = c;
        clear0(w.background);
        nLights = 0;
        findLights(w);
        begin();
        /* (the world's own transformation is not part of it) */
        for (int i = 0; i < w.n; i++) if (w.rendering) collect(w.child[i], view, w.alpha);
        flush();
    }
    private void findLights(Group g) {
        for (int i = 0; i < g.n; i++) {
            Node n = g.child[i];
            if (n instanceof Group) findLights((Group) n);
            else if (n instanceof SkinnedMesh) findLights(((SkinnedMesh) n).skeleton);
            else if (n instanceof Light && visible(n)) {
                Transform t = new Transform();
                n.to(n.root(), t.m);
                addLight((Light) n, t);
            }
        }
    }
    private static boolean visible(Node n) {
        for (; n != null; n = n.parent) if (!n.rendering) return false;
        return true;
    }
    public void render(Node n, Transform t) {
        if (n == null) throw new NullPointerException();
        if (!(n instanceof Mesh || n instanceof Sprite3D || n instanceof Group)) throw new IllegalArgumentException();
        bound();
        if (camera == null) throw new IllegalStateException("no camera");
        begin();
        float[] m = view;
        if (t != null) { M3g.mul(t16, view, t.m); m = t16; }
        collect0(n, m, 1);
        flush();
    }
    public void render(VertexBuffer v, IndexBuffer i, Appearance a, Transform t) { render(v, i, a, t, -1); }
    public void render(VertexBuffer v, IndexBuffer i, Appearance a, Transform t, int scope) {
        if (v == null || i == null || a == null) throw new NullPointerException();
        bound();
        if (camera == null) throw new IllegalStateException("no camera");
        if ((scope & camera.scope) == 0) return;
        float[] m = view;
        if (t != null) { M3g.mul(t16, view, t.m); m = t16; }
        System.arraycopy(camera.projection(), 0, f, M3g.F_PROJ, 16);
        setup = null;
        lightsOf = -1;
        draw(v, (TriangleStripArray) i, a, m, scope, 1, null, null, null);
    }

    /* The render queue: submeshes in scene order; drawn by layer, opaque before blended. */
    private Node[] qNode = new Node[64];
    private int[] qSub = new int[64], qKey = new int[64];
    private int nq, minKey, maxKey;

    private void begin() { nq = 0; minKey = 1000; maxKey = -1; }

    private void collect(Node n, float[] parent, float alpha) { if (n.rendering) collect0(n, parent, alpha); }

    /* parent: the parent's coordinates -> camera */
    private void collect0(Node n, float[] parent, float alpha) {
        if (!n.rendering) return;
        if (n instanceof Group) {
            Group g = (Group) n;
            M3g.mul(g.view, parent, g.local());
            alpha *= g.alpha;
            Node[] c = g.child;
            for (int i = 0; i < g.n; i++) if (c[i].rendering) collect0(c[i], g.view, alpha);
        }
        else if (n instanceof Mesh) {
            Mesh m = (Mesh) n;
            boolean skinned = n instanceof SkinnedMesh;
            boolean show = (n.scope & camera.scope) != 0 && m.vb.pos != null;
            if (!show && !skinned) return;
            M3g.mul(m.view, parent, m.local());
            m.fullAlpha = alpha * m.alpha;
            if (show) for (int i = 0; i < m.ib.length; i++) if (m.app[i] != null) add(m, i, m.app[i]);
            if (skinned) collect(((SkinnedMesh) m).skeleton, m.view, m.fullAlpha);
        }
        else if (n instanceof Sprite3D) {
            Sprite3D s = (Sprite3D) n;
            if ((n.scope & camera.scope) == 0 || s.app == null) return;
            M3g.mul(s.view, parent, s.local());
            s.fullAlpha = alpha * s.alpha;
            add(s, 0, s.app);
        }
    }
    private void add(Node n, int sub, Appearance a) {
        if (nq == qNode.length) {
            Node[] x = new Node[2 * nq]; int[] y = new int[2 * nq], z = new int[2 * nq];
            System.arraycopy(qNode, 0, x, 0, nq); System.arraycopy(qSub, 0, y, 0, nq); System.arraycopy(qKey, 0, z, 0, nq);
            qNode = x; qSub = y; qKey = z;
        }
        int key = (a.layer + 63) * 2;
        if (a.comp != null && a.comp.blending != CompositingMode.REPLACE) key++;
        qNode[nq] = n; qSub[nq] = sub; qKey[nq] = key;
        nq++;
        if (key < minKey) minKey = key;
        if (key > maxKey) maxKey = key;
    }
    private void flush() {
        System.arraycopy(camera.projection(), 0, f, M3g.F_PROJ, 16);
        setup = null;
        lightsOf = -1;
        for (int key = minKey; key <= maxKey; ) {
            int next = 1000;
            for (int i = 0; i < nq; i++) {
                int k = qKey[i];
                if (k == key) {
                    Node n = qNode[i];
                    if (n instanceof Sprite3D) sprite((Sprite3D) n);
                    else mesh((Mesh) n, qSub[i]);
                }
                else if (k > key && k < next) next = k;
            }
            key = next;
        }
        for (int i = 0; i < nq; i++) qNode[i] = null;
        nq = 0;
    }
    private Mesh deformed;                  // the mesh whose deformed arrays are in dPos, ...
    private float[] dPos, dNrm;
    private byte[] dCol;

    private void mesh(Mesh m, int i) {
        if (m instanceof MorphingMesh || m instanceof SkinnedMesh) {
            dPos = m.positions(); dNrm = m.normals(); dCol = m.colors();
            draw(m.vb, (TriangleStripArray) m.ib[i], m.app[i], m.view, m.scope, m.fullAlpha, dPos, dNrm, dCol);
        }
        else draw(m.vb, (TriangleStripArray) m.ib[i], m.app[i], m.view, m.scope, m.fullAlpha, null, null, null);
    }

    private Appearance setup;               // the appearance whose state is in st / f / o
    private VertexBuffer setupVB;
    private int lightsOf;                   // the scope the lights in f are for

    private void draw(VertexBuffer v, TriangleStripArray t, Appearance a, float[] m, int scope, float alpha, float[] pos, float[] nrm, byte[] col) {
        VertexArray p = v.pos;
        if (p == null) return;
        int[] s = st;
        float[] g = f;
        Object[] ob = o;
        /* vertices */
        if (pos != null) {
            System.arraycopy(m, 0, g, 0, 16);
            s[M3g.POS_SIZE] = 4;
            ob[M3g.O_POS] = pos;
        }
        else {
            float k = v.posScale;
            float[] b = v.posBias;
            if (k == 1 && b[0] == 0 && b[1] == 0 && b[2] == 0) System.arraycopy(m, 0, g, 0, 16);
            else for (int r = 0; r < 16; r += 4) {
                float x = m[r], y = m[r + 1], z = m[r + 2];
                g[r] = x * k; g[r + 1] = y * k; g[r + 2] = z * k;
                g[r + 3] = x * b[0] + y * b[1] + z * b[2] + m[r + 3];
            }
            s[M3g.POS_SIZE] = p.size;
            ob[M3g.O_POS] = p.data();
            System.arraycopy(p.box(), 0, g, M3g.F_BBOX, 6);
        }
        s[M3g.N_VERTS] = p.count;
        s[M3g.FIRST] = t.first; s[M3g.MIN] = t.min; s[M3g.MAX] = t.max; s[M3g.N_STRIPS] = t.strips.length;
        ob[M3g.O_IDX] = t.idx; ob[M3g.O_STRIPS] = t.strips;
        s[M3g.DEF_COLOR] = v.color;
        g[M3g.F_ALPHA] = alpha;
        if (col != null) { s[M3g.COL_COMPS] = v.col.comps; ob[M3g.O_COL] = col; }
        else if (v.col != null) { s[M3g.COL_COMPS] = v.col.comps; ob[M3g.O_COL] = v.col.b; }
        else { s[M3g.COL_COMPS] = 0; ob[M3g.O_COL] = null; }
        /* appearance */
        CompositingMode c = a.comp != null ? a.comp : DEF_COMP;
        PolygonMode pm = a.poly != null ? a.poly : DEF_POLY;
        int fl = pos == null ? M3g.HAS_BBOX : 0;
        if (pm.culling == PolygonMode.CULL_BACK) fl |= M3g.CULL_BACK; else if (pm.culling == PolygonMode.CULL_FRONT) fl |= M3g.CULL_FRONT;
        if (pm.winding == PolygonMode.WINDING_CW) fl |= M3g.CW;
        if (pm.shading == PolygonMode.SHADE_FLAT) fl |= M3g.FLAT;
        if (pm.perspective) fl |= M3g.PERSP;
        if (c.depthTest) fl |= M3g.DEPTH_TEST;
        if (c.depthWrite) fl |= M3g.DEPTH_WRITE;
        if (c.colorWrite) fl |= M3g.COLOR_WRITE;
        s[M3g.BLEND] = c.blending - CompositingMode.ALPHA;
        s[M3g.ALPHA_THR] = c.threshold;
        g[M3g.F_DEPTH] = c.factor; g[M3g.F_DEPTH + 1] = c.units;
        fog(a.fog);
        Material mat = a.material;
        s[M3g.N_LIGHTS] = 0;
        if (mat != null) {
            fl |= M3g.LIT;
            if (pm.twoSided) fl |= M3g.TWO_SIDED;
            if (pm.localCamera) fl |= M3g.LOCAL_VIEW;
            if (mat.tracking) fl |= M3g.TRACK;
            s[M3g.AMBIENT] = mat.ambient; s[M3g.DIFFUSE] = mat.diffuse; s[M3g.EMISSIVE] = mat.emissive; s[M3g.SPECULAR] = mat.specular;
            g[M3g.F_SHINE] = mat.shininess;
            M3g.normalMatrix(g, M3g.F_NRM, m);
            s[M3g.N_LIGHTS] = lights(scope);
            if (nrm != null) { s[M3g.NRM_SIZE] = 4; ob[M3g.O_NRM] = nrm; }
            else if (v.nrm != null) { s[M3g.NRM_SIZE] = v.nrm.size; ob[M3g.O_NRM] = v.nrm.data(); }
            else { s[M3g.NRM_SIZE] = 0; ob[M3g.O_NRM] = null; }
        }
        else { s[M3g.NRM_SIZE] = 0; ob[M3g.O_NRM] = null; }
        s[M3g.FLAGS] = fl;
        int n = 0;
        if (a.tex0 != null && v.tc0 != null) texture(n++, a.tex0, v.tc0, v.tcScale0, v.tcBias0);
        if (a.tex1 != null && v.tc1 != null) texture(n++, a.tex1, v.tc1, v.tcScale1, v.tcBias1);
        s[M3g.N_TEX] = n;
        M3g.draw(s, g, ob);
    }
    private void fog(Fog g) {
        if (g == null) { st[M3g.FOG] = 0; return; }
        st[M3g.FOG] = g.mode == Fog.LINEAR ? 1 : 2;
        st[M3g.FOG_COLOR] = g.color;
        f[M3g.F_FOG] = g.near; f[M3g.F_FOG + 1] = g.far; f[M3g.F_FOG + 2] = g.density;
    }
    /* what the renderer still needs until the end of the frame */
    private Object[] live = new Object[32];
    private int nLive;
    private void keep(Image2D i) {
        for (int k = nLive - 1; k >= 0 && k >= nLive - 8; k--) if (live[k] == i) return;
        if (nLive == live.length) { Object[] t = new Object[2 * nLive]; System.arraycopy(live, 0, t, 0, nLive); live = t; }
        live[nLive++] = i;
    }
    private void texture(int n, Image2D i, int func, int color, boolean clampS, boolean clampT) {
        keep(i);
        int q = M3g.TEX + n * M3g.TEX_STRIDE;
        int[] s = st;
        Object px = i.texels();
        s[q] = i.fmt;
        s[q + 10] = i.texFlags; s[q + 11] = i.key;
        s[q + 1] = i.format - Image2D.ALPHA;
        s[q + 2] = Image2D.log2(i.w); s[q + 3] = Image2D.log2(i.h);
        s[q + 4] = clampS ? 1 : 0; s[q + 5] = clampT ? 1 : 0;
        s[q + 6] = func; s[q + 7] = color;
        o[M3g.O_TEX + 3 * n + 1] = px; o[M3g.O_TEX + 3 * n + 2] = i.pal;
    }
    private void texture(int n, Texture2D t, VertexArray tc, float k, float[] b) {
        texture(n, t.image, t.func - Texture2D.FUNC_ADD, t.color, t.wrapS == Texture2D.WRAP_CLAMP, t.wrapT == Texture2D.WRAP_CLAMP);
        int q = M3g.TEX + n * M3g.TEX_STRIDE, r = M3g.F_TEX + 8 * n;
        st[q + 8] = tc.size; st[q + 9] = tc.comps;
        o[M3g.O_TEX + 3 * n] = tc.data();
        float[] m = t.local(), g = f;
        for (int i = 0; i < 8; i += 4, r += 4) {
            float x = m[i], y = m[i + 1], z = m[i + 2];
            g[r] = x * k; g[r + 1] = y * k; g[r + 2] = z * k;
            g[r + 3] = x * b[0] + y * b[1] + z * b[2] + m[i + 3];
        }
    }
    /* The lights that shine on a scope, in camera coordinates. */
    private int lightCount;
    private int lights(int scope) {
        if (lightsOf == scope && setup == DEF_APP) return lightCount;
        int n = 0;
        float[] m = mv, g = f;
        for (int i = 0; i < nLights && n < M3g.MAX_LIGHTS; i++) {
            Light l = light[i];
            if (l == null || !l.rendering || (l.scope & scope) == 0) continue;
            M3g.mul(m, view, lightM[i]);
            int q = M3g.F_LIGHTS + n * M3g.LIGHT_STRIDE;
            float k = l.intensity / 255;
            g[q] = l.mode - Light.AMBIENT;
            g[q + 1] = (l.color >> 16 & 255) * k; g[q + 2] = (l.color >> 8 & 255) * k; g[q + 3] = (l.color & 255) * k;
            g[q + 4] = m[3]; g[q + 5] = m[7]; g[q + 6] = m[11];
            float x = m[2], y = m[6], z = m[10], d = (float) Math.sqrt(x * x + y * y + z * z);
            d = d > 0 ? (l.mode == Light.SPOT ? -1 : 1) / d : 0;
            g[q + 7] = x * d; g[q + 8] = y * d; g[q + 9] = z * d;
            g[q + 10] = l.a0; g[q + 11] = l.a1; g[q + 12] = l.a2;
            g[q + 13] = (float) Math.cos(l.spotAngle * 0.017453292f); g[q + 14] = l.spotExponent;
            n++;
        }
        lightsOf = scope;
        setup = DEF_APP;
        return lightCount = n;
    }

    /* ---- sprites ---- */
    private final float[] sv = new float[16];
    private void sprite(Sprite3D s) {
        if (s.cropW == 0 || s.cropH == 0) return;
        float[] m = s.view, v = sv, p = camera.projection();
        /* the middle and points half a unit to the right and up, in camera coordinates */
        for (int i = 0; i < 12; i++) v[i] = 0;
        v[3] = v[7] = v[11] = 1; v[4] = 0.5f; v[9] = 0.5f;
        M3g.apply(m, v, 3);
        for (int k = 0; k < 12; k += 4) { float w = 1 / v[k + 3]; v[k] *= w; v[k + 1] *= w; v[k + 2] *= w; v[k + 3] = 1; }
        float dx = dist(v, 0, 4), dy = dist(v, 0, 8), ez = v[2];
        v[4] = v[0] + dx; v[5] = v[1]; v[6] = v[2];
        v[8] = v[0]; v[9] = v[1] + dy; v[10] = v[2];
        M3g.apply(p, v, 3);
        if (v[3] <= 0 || v[7] <= 0 || v[11] <= 0) return;
        float x = v[0] / v[3], y = v[1] / v[3], z = v[2] / v[3];
        if (z < -1 || z > 1) return;
        float px = vx + ox + (x + 1) * vw / 2, py = vy + oy + (1 - y) * vh / 2, hw, hh;
        int cw = Math.abs(s.cropW), ch = Math.abs(s.cropH);
        if (s.scaled) { hw = Math.abs(v[4] / v[7] - x) * vw / 2; hh = Math.abs(v[9] / v[11] - y) * vh / 2; }
        else { hw = cw / 2f; hh = ch / 2f; px = (int) (px - hw + 0.5f) + hw; py = (int) (py - hh + 0.5f) + hh; }
        /* only the part of the crop rectangle that is in the image */
        int x0 = Math.max(0, s.cropX), y0 = Math.max(0, s.cropY), x1 = Math.min(s.image.w, s.cropX + cw), y1 = Math.min(s.image.h, s.cropY + ch);
        if (x0 >= x1 || y0 >= y1) return;
        float fx = 2 * hw / cw, fy = 2 * hh / ch;
        float l = px - hw + (x0 - s.cropX) * fx, r = px - hw + (x1 - s.cropX) * fx;
        float t = py - hh + (y0 - s.cropY) * fy, b = py - hh + (y1 - s.cropY) * fy;
        rect[0] = s.cropW < 0 ? 2 * px - r : l; rect[2] = s.cropW < 0 ? 2 * px - l : r;
        rect[1] = s.cropH < 0 ? 2 * py - b : t; rect[3] = s.cropH < 0 ? 2 * py - t : b;
        rect[4] = (z * (range[1] - range[0]) + range[1] + range[0]) / 2;
        rect[5] = s.cropW < 0 ? x1 : x0; rect[7] = s.cropW < 0 ? x0 : x1;
        rect[6] = s.cropH < 0 ? y1 : y0; rect[8] = s.cropH < 0 ? y0 : y1;
        CompositingMode c = s.app.comp != null ? s.app.comp : DEF_COMP;
        int[] a = st;
        a[M3g.FLAGS] = (c.depthTest ? M3g.DEPTH_TEST : 0) | (c.depthWrite ? M3g.DEPTH_WRITE : 0) | (c.colorWrite ? M3g.COLOR_WRITE : 0);
        a[M3g.BLEND] = c.blending - CompositingMode.ALPHA;
        a[M3g.ALPHA_THR] = c.threshold;
        f[M3g.F_DEPTH] = c.factor; f[M3g.F_DEPTH + 1] = c.units;
        /* colour: the image, its alpha times the node's */
        a[M3g.DEF_COLOR] = Material.byteOf(s.fullAlpha) << 24 | 0xFFFFFF;
        f[M3g.F_ALPHA] = 1;
        a[M3g.N_TEX] = 1;
        fog(s.app.fog);
        if (a[M3g.FOG] != 0) {                              // the renderer takes the finished factor
            Fog g = s.app.fog;
            float k = g.mode == Fog.LINEAR ? (g.far != g.near ? (g.far + ez) / (g.far - g.near) : 1) : (float) Math.exp(g.density * ez);
            f[M3g.F_FOG + 2] = k < 0 ? 0 : k > 1 ? 1 : k;
        }
        texture(0, s.image.texture(), 3, 0, true, true);
        M3g.rect(st, f, rect, o);
    }
    private static float dist(float[] v, int a, int b) {
        float x = v[b] - v[a], y = v[b + 1] - v[a + 1], z = v[b + 2] - v[a + 2];
        return (float) Math.sqrt(x * x + y * y + z * z);
    }
}
