package j2me;

import java.io.ByteArrayOutputStream;
import javax.microedition.m3g.*;

/* Self test of javax.microedition.m3g: results that can be worked out by hand.
 *     tools/console.py "run /lib/midp.jar j2me/M3gTest" "wait 20" */
public class M3gTest {
    private static int checks, bad;

    private static void ok(String what, boolean c) {
        checks++;
        if (!c) { bad++; if (bad < 60) System.out.println("[m3gtest] WRONG " + what); }
    }
    private static void eq(String what, float a, float b, float tol) {
        float d = a - b;
        checks++;
        if (!(d <= tol && d >= -tol)) { bad++; if (bad < 60) System.out.println("[m3gtest] WRONG " + what + ": " + a + ", expected " + b); }
    }
    private static void eq(String what, float a, float b) { eq(what, a, b, 0.002f); }
    private static void vec(String what, float[] a, float x, float y, float z) { eq(what + ".x", a[0], x); eq(what + ".y", a[1], y); eq(what + ".z", a[2], z); }
    private static float[] v4(float x, float y, float z) { return new float[] { x, y, z, 1 }; }
    private interface Code { void run() throws Exception; }
    private static void fails(String what, Class e, Code c) {
        checks++;
        try { c.run(); } catch (Throwable t) { if (e.isInstance(t)) return; System.out.println("[m3gtest] " + what + " threw " + t); bad++; return; }
        bad++;
        System.out.println("[m3gtest] WRONG " + what + ": no exception");
    }

    /* ---- transforms ---- */
    private static void transforms() {
        Transform t = new Transform();
        t.postTranslate(1, 2, 3);
        t.postRotate(90, 0, 0, 1);
        t.postScale(2, 3, 4);
        float[] v = v4(1, 1, 1);
        t.transform(v);
        vec("T R S", v, 1 - 3, 2 + 2, 3 + 4);
        Transform i = new Transform(t);
        i.invert();
        i.transform(v);
        vec("inverse", v, 1, 1, 1);
        i.postMultiply(t);
        float[] m = new float[16];
        i.get(m);
        for (int k = 0; k < 16; k++) eq("inverse * matrix " + k, m[k], k % 5 == 0 ? 1 : 0);
        t.set(new float[] { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 });
        t.transpose();
        t.get(m);
        for (int k = 0; k < 16; k++) eq("transpose " + k, m[k], k / 4 + 4 * (k % 4));
        t.setIdentity();
        t.postRotateQuat(0, 0, 2, 2);                           // 90 degrees around z, not normalized
        v = v4(1, 0, 0);
        t.transform(v);
        vec("quaternion", v, 0, 1, 0);
        fails("singular invert", ArithmeticException.class, new Code() { public void run() { Transform s = new Transform(); s.postScale(0, 1, 1); s.invert(); } });
        fails("zero axis", IllegalArgumentException.class, new Code() { public void run() { new Transform().postRotate(10, 0, 0, 0); } });

        Group a = new Group(), b = new Group(), c = new Group();
        a.addChild(b); b.addChild(c);
        a.setTranslation(10, 0, 0);
        b.setOrientation(90, 0, 1, 0);
        c.setTranslation(0, 0, 5);
        c.setScale(2, 2, 2);
        Transform x = new Transform();
        ok("getTransformTo", c.getTransformTo(a, x));
        v = v4(0, 1, 1);
        x.transform(v);
        vec("c -> a", v, 7, 2, 0);                              // (0, 2, 2) + (0, 0, 5), turned around y: z -> x
        ok("a -> c", a.getTransformTo(c, x));
        x.transform(v);
        vec("a -> c", v, 0, 1, 1);
        ok("other tree", !c.getTransformTo(new Group(), x));
        float[] o = new float[4];
        b.getOrientation(o);
        eq("angle", o[0], 90, 0.01f); eq("axis y", o[2], 1);
        b.postRotate(90, 0, 1, 0);
        b.getOrientation(o);
        eq("postRotate", o[0], 180, 0.01f);
        Transform g = new Transform();
        g.postTranslate(0, 0, 1);
        c.setTransform(g);                                      // C = T R S M
        c.getCompositeTransform(x);
        v = v4(0, 0, 0);
        x.transform(v);
        vec("generic", v, 0, 0, 7);
        fails("cycle", IllegalArgumentException.class, new Code() { public void run() { Group p = new Group(), q = new Group(); p.addChild(q); q.addChild(p); } });
        fails("two parents", IllegalArgumentException.class, new Code() { public void run() { Group p = new Group(), q = new Group(), r = new Group(); p.addChild(r); q.addChild(r); } });
        fails("world as a child", IllegalArgumentException.class, new Code() { public void run() { new Group().addChild(new World()); } });

        /* alignment */
        Group w = new Group(), cam = new Group(), aim = new Group();
        w.addChild(cam); w.addChild(aim);
        cam.setTranslation(1, 0, 0);
        aim.setTranslation(1, 0, -5);
        cam.setAlignment(aim, Node.ORIGIN, null, Node.NONE);
        cam.align(null);
        cam.getTransformTo(w, x);
        v = new float[] { 0, 0, 1, 0 };
        x.transform(v);
        vec("aligned z axis", v, 0, 0, -1);
        aim.setTranslation(3, 4, 0);
        cam.setAlignment(aim, Node.ORIGIN, w, Node.Y_AXIS);
        cam.align(null);
        cam.getTransformTo(w, x);
        v = new float[] { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0 };
        x.transform(v);
        float l = (float) Math.sqrt(9 + 16 + 25);
        float[] z = { v[0], v[1], v[2] };
        aim.translate(0, 0, 0);
        float[] at = new float[3];
        aim.getTranslation(at);
        float dx = at[0] - 1, dy = at[1], dz = at[2], dl = (float) Math.sqrt(dx * dx + dy * dy + dz * dz);
        vec("look at", z, dx / dl, dy / dl, dz / dl);
        eq("up stays up", v[5], (float) Math.sqrt(dx * dx + dz * dz) / dl);      // the cosine of the pitch
        eq("no roll", v[9], 0);                                 // the x axis is horizontal
    }

    /* ---- animation ---- */
    private static void animation() {
        KeyframeSequence k = new KeyframeSequence(3, 3, KeyframeSequence.LINEAR);
        k.setKeyframe(0, 0, new float[] { 0, 0, 0 });
        k.setKeyframe(1, 100, new float[] { 10, 20, 30 });
        k.setKeyframe(2, 300, new float[] { 10, 20, -30 });
        k.setDuration(400);
        AnimationController c = new AnimationController();
        AnimationTrack t = new AnimationTrack(k, AnimationTrack.TRANSLATION);
        t.setController(c);
        Group g = new Group(), root = new Group();
        root.addChild(g);
        g.addAnimationTrack(t);
        float[] v = new float[4];
        root.animate(50); g.getTranslation(v); vec("linear 50", v, 5, 10, 15);
        root.animate(200); g.getTranslation(v); vec("linear 200", v, 10, 20, 0);
        root.animate(1000); g.getTranslation(v); vec("constant end", v, 10, 20, -30);
        k.setRepeatMode(KeyframeSequence.LOOP);
        root.animate(450); g.getTranslation(v); vec("loop", v, 5, 10, 15);
        root.animate(350); g.getTranslation(v); vec("loop wrap", v, 5, 10, -15);
        c.setSpeed(2, 0);
        root.animate(25); g.getTranslation(v); vec("speed", v, 5, 10, 15);
        c.setPosition(100, 1000);
        root.animate(1000); g.getTranslation(v); vec("position", v, 10, 20, 30);
        eq("getPosition", c.getPosition(1010), 120);
        c.setActiveInterval(2000, 3000);
        g.setTranslation(7, 7, 7);
        int valid = root.animate(1500); g.getTranslation(v); vec("inactive", v, 7, 7, 7);
        ok("validity " + valid, valid > 0 && valid <= 500);
        c.setActiveInterval(0, 0);
        /* two tracks of one property: weighted sum */
        KeyframeSequence k2 = new KeyframeSequence(1, 3, KeyframeSequence.STEP);
        k2.setKeyframe(0, 0, new float[] { 100, 0, 0 });
        k2.setDuration(1);
        AnimationTrack t2 = new AnimationTrack(k2, AnimationTrack.TRANSLATION);
        AnimationController c2 = new AnimationController();
        c2.setWeight(0.5f);
        t2.setController(c2);
        c.setSpeed(1, 0); c.setPosition(0, 0);
        g.addAnimationTrack(t2);
        root.animate(50); g.getTranslation(v); vec("weights", v, 55, 10, 15);
        /* quaternions */
        KeyframeSequence q = new KeyframeSequence(2, 4, KeyframeSequence.SLERP);
        float h = (float) Math.sqrt(0.5);
        q.setKeyframe(0, 0, new float[] { 0, 0, 0, 1 });
        q.setKeyframe(1, 100, new float[] { 0, 0, h, h });
        q.setDuration(100);
        Group s = new Group();
        AnimationTrack qt = new AnimationTrack(q, AnimationTrack.ORIENTATION);
        qt.setController(new AnimationController());
        s.addAnimationTrack(qt);
        s.animate(50); s.getOrientation(v); eq("slerp", v[0], 45, 0.05f); eq("slerp axis", v[3], 1);
        KeyframeSequence sq = new KeyframeSequence(4, 4, KeyframeSequence.SQUAD);
        for (int i = 0; i < 4; i++) sq.setKeyframe(i, i * 100, new float[] { 0, 0, (float) Math.sin(i * Math.PI / 12), (float) Math.cos(i * Math.PI / 12) });
        sq.setDuration(400);
        s.removeAnimationTrack(qt);
        AnimationTrack st = new AnimationTrack(sq, AnimationTrack.ORIENTATION);
        st.setController(new AnimationController());
        s.addAnimationTrack(st);
        s.animate(150); s.getOrientation(v); eq("squad, even rotation", v[0], 45, 0.2f);
        s.animate(200); s.getOrientation(v); eq("squad at a key", v[0], 60, 0.05f);
        KeyframeSequence sp = new KeyframeSequence(4, 1, KeyframeSequence.SPLINE);
        for (int i = 0; i < 4; i++) sp.setKeyframe(i, i * 100, new float[] { i * i });
        sp.setDuration(300);
        Camera cam = new Camera();
        cam.setPerspective(1, 1, 1, 100);
        AnimationTrack ft = new AnimationTrack(sp, AnimationTrack.FAR_DISTANCE);
        ft.setController(new AnimationController());
        cam.addAnimationTrack(ft);
        cam.animate(150);
        float[] p = new float[4];
        cam.getProjection(p);
        eq("spline", p[3], 2.25f, 0.01f);                       // Catmull-Rom of a parabola is exact
        cam.animate(200); cam.getProjection(p); eq("spline at a key", p[3], 4);
        fails("wrong property", IllegalArgumentException.class, new Code() { public void run() {
            new Group().addAnimationTrack(new AnimationTrack(new KeyframeSequence(1, 1, KeyframeSequence.STEP), AnimationTrack.DENSITY)); } });
        fails("wrong components", IllegalArgumentException.class, new Code() { public void run() {
            new AnimationTrack(new KeyframeSequence(1, 2, KeyframeSequence.STEP), AnimationTrack.TRANSLATION); } });
        KeyframeSequence vis = new KeyframeSequence(2, 1, KeyframeSequence.STEP);
        vis.setKeyframe(0, 0, new float[] { 1 }); vis.setKeyframe(1, 100, new float[] { 0 });
        vis.setDuration(200); vis.setRepeatMode(KeyframeSequence.LOOP);
        Group n = new Group();
        AnimationTrack vt = new AnimationTrack(vis, AnimationTrack.VISIBILITY);
        vt.setController(new AnimationController());
        n.addAnimationTrack(vt);
        n.animate(50); ok("visible", n.isRenderingEnabled());
        n.animate(150); ok("hidden", !n.isRenderingEnabled());
        n.animate(250); ok("visible again", n.isRenderingEnabled());
    }

    /* ---- objects ---- */
    private static VertexBuffer quad(int size, int z) {         // a square in the plane z, counterclockwise strip
        VertexArray p = new VertexArray(4, 3, 2);
        short s = (short) size, zz = (short) z;
        p.set(0, 4, new short[] { (short) -s, (short) -s, zz, s, (short) -s, zz, (short) -s, s, zz, s, s, zz });
        VertexBuffer v = new VertexBuffer();
        v.setPositions(p, 1, null);
        return v;
    }
    private static TriangleStripArray strip() { return new TriangleStripArray(0, new int[] { 4 }); }
    private static Mesh square(int size, int z, int color) {
        VertexBuffer v = quad(size, z);
        v.setDefaultColor(color);
        return new Mesh(v, strip(), new Appearance());
    }

    private static void objects() {
        Group g = new Group();
        Mesh m = square(1, 0, -1);
        m.setUserID(5);
        g.addChild(m);
        m.getAppearance(0).setUserID(9);
        ok("find node", g.find(5) == m);
        ok("find appearance", g.find(9) == m.getAppearance(0));
        ok("find nothing", g.find(77) == null);
        ok("references", m.getReferences(null) == 3);
        Group d = (Group) g.duplicate();
        ok("duplicate children", d.getChildCount() == 1 && d.getChild(0) != m && d.getChild(0) instanceof Mesh);
        ok("duplicate shares", ((Mesh) d.getChild(0)).getVertexBuffer() == m.getVertexBuffer());
        ok("duplicate parent", d.getChild(0).getParent() == d && d.getParent() == null);
        g.removeChild(m);
        ok("removed", g.getChildCount() == 0 && m.getParent() == null);
        TriangleStripArray t = new TriangleStripArray(new int[] { 0, 1, 2, 3, 7, 8, 9 }, new int[] { 4, 3 });
        int[] idx = new int[9];
        ok("index count", t.getIndexCount() == 9);
        t.getIndices(idx);
        int[] want = { 0, 1, 2, 2, 1, 3, 7, 8, 9 };
        for (int i = 0; i < 9; i++) ok("index " + i + " = " + idx[i], idx[i] == want[i]);
        VertexArray a = new VertexArray(3, 2, 1);
        a.set(1, 2, new byte[] { 1, 2, 3, 4 });
        byte[] b = new byte[6];
        a.get(0, 3, b);
        ok("vertex array", b[0] == 0 && b[2] == 1 && b[5] == 4);
        fails("vertex array range", IndexOutOfBoundsException.class, new Code() { public void run() { new VertexArray(2, 3, 1).set(1, 2, new byte[6]); } });
        fails("vertex counts", IllegalArgumentException.class, new Code() { public void run() { VertexBuffer v = quad(1, 0); v.setNormals(new VertexArray(5, 3, 1)); } });
        fails("texture size", IllegalArgumentException.class, new Code() { public void run() { new Texture2D(new Image2D(Image2D.RGB, 3, 4)); } });
        Camera c = new Camera();
        c.setPerspective(90, 1, 1, 3);
        Transform x = new Transform();
        ok("projection type", c.getProjection(x) == Camera.PERSPECTIVE);
        float[] p = new float[16];
        x.get(p);
        eq("p00", p[0], 1); eq("p11", p[5], 1); eq("p22", p[10], -2); eq("p23", p[11], -3); eq("p32", p[14], -1);
        c.setParallel(4, 2, 1, 5);
        c.getProjection(x); x.get(p);
        eq("o00", p[0], 0.25f); eq("o11", p[5], 0.5f); eq("o22", p[10], -0.5f); eq("o23", p[11], -1.5f);
    }

    /* ---- picking, deformation ---- */
    private static void picking() {
        Group g = new Group();
        Mesh far = square(10, -20, -1), near = square(10, -10, -1);
        g.addChild(far); g.addChild(near);
        RayIntersection r = new RayIntersection();
        ok("pick", g.pick(-1, 1, 2, 0, 0, 0, -1, r));
        ok("the nearer one", r.getIntersected() == near);
        eq("distance", r.getDistance(), 10);
        near.setPickingEnable(false);
        ok("pick behind", g.pick(-1, 1, 2, 0, 0, 0, -1, r) && r.getIntersected() == far);
        eq("distance behind", r.getDistance(), 20);
        ok("miss", !g.pick(-1, 11, 2, 0, 0, 0, -1, r));
        ok("from behind: culled", !g.pick(-1, 0, 0, -50, 0, 0, 1, r));
        near.setPickingEnable(true);
        near.setTranslation(0, 0, 5);
        near.setOrientation(180, 0, 1, 0);                      // turned around: its back is towards us, at z = +15
        ok("turned", g.pick(-1, 0, 0, 30, 0, 0, -1, r) && r.getIntersected() == far);
        near.setOrientation(0, 0, 1, 0);
        near.setScope(2);
        ok("scope", g.pick(1, 0, 0, 0, 0, 0, -1, r) && r.getIntersected() == far);
        /* through the camera */
        Camera c = new Camera();
        c.setPerspective(90, 1, 1, 100);
        g.addChild(c);
        ok("camera pick", g.pick(-1, 0.5f, 0.5f, c, r));
        ok("camera hit", r.getIntersected() == near);
        eq("camera distance", r.getDistance(), (5 - 1) / 99f);  // along the ray from the near to the far plane
        ok("camera miss", !g.pick(1, 0.95f, 0.5f, c, r));       // 18 units to the side at z = -20

        /* morphing: base and two targets */
        VertexBuffer b = quad(10, 0), t1 = quad(10, 8), t2 = quad(20, 0);
        MorphingMesh m = new MorphingMesh(b, new VertexBuffer[] { t1, t2 }, strip(), new Appearance());
        m.setWeights(new float[] { 0.5f, 1 });
        Group mg = new Group();
        mg.addChild(m);
        ok("morphed size", mg.pick(-1, 15, 0, 50, 0, 0, -1, r));
        eq("morphed z", r.getDistance(), 46);
        m.setWeights(new float[] { 0, 0 });
        ok("not morphed", !mg.pick(-1, 15, 0, 50, 0, 0, -1, r));

        /* skinning: the upper two vertices follow a bone */
        Group skel = new Group(), bone = new Group();
        skel.addChild(bone);
        SkinnedMesh s = new SkinnedMesh(quad(10, 0), strip(), new Appearance(), skel);
        bone.setTranslation(0, 10, 0);
        s.addTransform(bone, 1, 2, 2);
        bone.translate(0, 0, 20);                               // moves the upper edge to z = 20
        Group sg = new Group();
        sg.addChild(s);
        ok("skinned", sg.pick(-1, 0, 0, 50, 0, 0, -1, r));
        eq("skinned z", r.getDistance(), 40);                   // half way between z = 0 and z = 20
        ok("skinned lower part", sg.pick(-1, 0, -5, 50, 0, 0, -1, r));
        eq("lower z", r.getDistance(), 45);
        Transform rest = new Transform();
        s.getBoneTransform(bone, rest);
        float[] v = v4(0, 10, 0);
        rest.transform(v);
        vec("rest position", v, 0, 0, 0);
        int[] ids = new int[4];
        ok("bone vertices", s.getBoneVertices(bone, ids, null) == 2 && ids[0] == 2 && ids[1] == 3);
        SkinnedMesh copy = (SkinnedMesh) s.duplicate();
        ((Group) copy.getSkeleton().getChild(0)).translate(0, 0, 20);
        Group cg = new Group();
        cg.addChild(copy);
        ok("copy", cg.pick(-1, 0, 0, 90, 0, 0, -1, r));
        eq("the copy has its own skeleton", r.getDistance(), 70);
        ok("original", sg.pick(-1, 0, 0, 50, 0, 0, -1, r));
        eq("the original did not change", r.getDistance(), 40);
    }

    /* ---- rendering ---- */
    private static final int W = 64, H = 64;
    private static Image2D img;
    private static Graphics3D g3;
    private static int[] px = new int[W * H];

    /* what was drawn: through a sprite image of the target (its pixels are not readable otherwise) */
    private static void read() {
        javax.microedition.lcdui.Image im = javax.microedition.lcdui.Image.createImage(W, H);
        g3.bindTarget(im.getGraphics());
        Background b = new Background();
        b.setImage(img);
        g3.clear(b);
        g3.releaseTarget();
        im.getRGB(px, 0, W, 0, 0, W, H);
    }
    private static void pixel(String what, int x, int y, int rgb) {
        int c = px[y * W + x];
        for (int s = 0; s <= 16; s += 8) {
            int d = (c >> s & 255) - (rgb >> s & 255);
            checks++;
            if (d > 9 || d < -9) {
                bad++;
                if (bad < 60) System.out.println("[m3gtest] WRONG " + what + " at " + x + "," + y + ": " + Integer.toHexString(c & 0xFFFFFF) + ", expected " + Integer.toHexString(rgb));
                return;
            }
        }
    }
    private static Camera ortho() {                              // 1 unit = 1 pixel, (0, 0) in the middle, z from -1 to -100
        Camera c = new Camera();
        c.setParallel(H, 1, 1, 100);
        return c;
    }
    private static void begin(int color) {
        g3.bindTarget(img);
        Background b = new Background();
        b.setColor(color);
        g3.clear(b);
        g3.setCamera(ortho(), null);
        g3.resetLights();
    }
    private static void end() { g3.releaseTarget(); read(); }

    private static void rendering() {
        g3 = Graphics3D.getInstance();
        img = new Image2D(Image2D.RGB, W, H);
        fails("not bound", IllegalStateException.class, new Code() { public void run() { g3.clear(null); } });

        begin(0xFF204060);
        g3.render(square(16, -50, 0xFFFF0000), null);
        g3.render(square(8, -60, 0xFF00FF00), null);             // behind
        g3.render(square(4, -40, 0xFF0000FF), null);             // in front
        end();
        pixel("background", 2, 2, 0x204060);
        pixel("red", 20, 20, 0xFF0000);
        pixel("hidden green", 26, 26, 0xFF0000);
        pixel("blue", 32, 32, 0x0000FF);
        pixel("edge inside", 16, 16, 0xFF0000); pixel("edge outside", 15, 16, 0x204060);
        pixel("edge inside", 47, 47, 0xFF0000); pixel("edge outside", 48, 47, 0x204060);

        begin(0xFF000000);                                       // culling, winding
        Transform back = new Transform();
        back.postRotate(180, 0, 1, 0);
        back.postTranslate(0, 0, 100);
        Mesh m = square(16, -50, 0xFFFF0000);
        g3.render(m, back);
        end();
        pixel("back face culled", 32, 32, 0);
        begin(0xFF000000);
        PolygonMode pm = new PolygonMode();
        pm.setCulling(PolygonMode.CULL_FRONT);
        m.getAppearance(0).setPolygonMode(pm);
        g3.render(m, back);
        end();
        pixel("front culled: back visible", 32, 32, 0xFF0000);
        begin(0xFF000000);
        pm.setCulling(PolygonMode.CULL_BACK);
        pm.setWinding(PolygonMode.WINDING_CW);
        g3.render(m, null);
        end();
        pixel("clockwise winding", 32, 32, 0);

        begin(0xFF0000FF);                                       // blending
        CompositingMode cm = new CompositingMode();
        cm.setBlending(CompositingMode.ALPHA);
        m = square(16, -50, 0x80FF0000);
        m.getAppearance(0).setCompositingMode(cm);
        g3.render(m, null);
        end();
        pixel("alpha", 32, 32, 0x80007F);
        begin(0xFF404040);
        cm.setBlending(CompositingMode.ALPHA_ADD);
        g3.render(m, null);
        end();
        pixel("add", 32, 32, 0xC04040);
        begin(0xFF808080);
        cm.setBlending(CompositingMode.MODULATE);
        m.getVertexBuffer().setDefaultColor(0xFF8000FF);
        g3.render(m, null);
        end();
        pixel("modulate", 32, 32, 0x400080);
        begin(0xFF808080);
        cm.setBlending(CompositingMode.REPLACE);
        cm.setAlphaThreshold(0.6f);
        m.getVertexBuffer().setDefaultColor(0x80FF0000);
        g3.render(m, null);
        end();
        pixel("alpha test", 32, 32, 0x808080);
        cm.setAlphaThreshold(0.4f);
        begin(0xFF808080);
        g3.render(m, null);
        end();
        pixel("alpha test passed", 32, 32, 0xFF0000);

        begin(0xFF000000);                                       // a translucent mesh is drawn last, whatever the order
        Group g = new Group();
        Mesh glass = square(16, -30, 0x80FFFFFF);
        CompositingMode am = new CompositingMode();
        am.setBlending(CompositingMode.ALPHA);
        am.setDepthWriteEnable(false);
        glass.getAppearance(0).setCompositingMode(am);
        g.addChild(glass);
        g.addChild(square(16, -50, 0xFFFF0000));
        g3.render(g, null);
        end();
        pixel("glass over red", 32, 32, 0xFF8080);

        begin(0xFF000000);                                       // layers
        Mesh first = square(16, -90, 0xFF00FF00), second = square(16, -50, 0xFFFF0000);
        CompositingMode nz = new CompositingMode();
        nz.setDepthTestEnable(false);
        first.getAppearance(0).setCompositingMode(nz);
        first.getAppearance(0).setLayer(5);
        g = new Group();
        g.addChild(first); g.addChild(second);
        g3.render(g, null);
        end();
        pixel("layer 5 on top", 32, 32, 0x00FF00);

        begin(0xFF000000);                                       // vertex colours
        m = square(32, -50, -1);
        VertexArray col = new VertexArray(4, 3, 1);
        col.set(0, 4, new byte[] { 0, 0, 0, (byte) 255, 0, 0, 0, 0, 0, (byte) 255, 0, 0 });
        m.getVertexBuffer().setColors(col);
        g3.render(m, null);
        end();
        pixel("gradient left", 1, 32, 0x050000); pixel("gradient middle", 32, 40, 0x800000); pixel("gradient right", 62, 20, 0xFA0000);

        begin(0xFF000000);                                       // fog
        m = square(16, -50, 0xFFFF0000);
        Fog fog = new Fog();
        fog.setColor(0x0000FF);
        fog.setLinear(0, 100);
        m.getAppearance(0).setFog(fog);
        g3.render(m, null);
        end();
        pixel("linear fog", 32, 32, 0x80007F);
        begin(0xFF000000);
        fog.setMode(Fog.EXPONENTIAL);
        fog.setDensity(0.0138629f);                              // exp(-50 d) = 0.5
        g3.render(m, null);
        end();
        pixel("exponential fog", 32, 32, 0x80007F);

        /* lights */
        m = square(16, -50, -1);
        VertexArray n = new VertexArray(4, 3, 1);
        n.set(0, 4, new byte[] { 0, 0, 127, 0, 0, 127, 0, 0, 127, 0, 0, 127 });
        m.getVertexBuffer().setNormals(n);
        Material mat = new Material();
        mat.setColor(Material.DIFFUSE, 0xFF8040C0);
        mat.setColor(Material.AMBIENT, 0x00FF0000);
        m.getAppearance(0).setMaterial(mat);
        Light l = new Light();
        begin(0xFF000000);
        g3.addLight(l, null);                                    // shines along -z, straight at the square
        g3.render(m, null);
        end();
        pixel("directional", 32, 32, 0x8040C0);
        begin(0xFF000000);
        Transform tilt = new Transform();
        tilt.postRotate(60, 0, 1, 0);
        g3.addLight(l, tilt);
        g3.render(m, null);
        end();
        pixel("60 degrees", 32, 32, 0x402060);
        begin(0xFF000000);
        Light amb = new Light();
        amb.setMode(Light.AMBIENT);
        amb.setIntensity(0.5f);
        g3.addLight(amb, null);
        g3.render(m, null);
        end();
        pixel("ambient", 32, 32, 0x800000);
        begin(0xFF000000);
        Light omni = new Light();
        omni.setMode(Light.OMNI);
        omni.setAttenuation(0, 0, 0.0004f);                      // 1 at a distance of 50
        Transform above = new Transform();
        g3.addLight(omni, above);
        g3.render(m, null);
        end();
        pixel("omni", 32, 32, 0x613091);                          // lit at the corners: cos * attenuation = 0.76
        begin(0xFF000000);
        Light spot = new Light();
        spot.setMode(Light.SPOT);
        spot.setSpotAngle(10);
        g3.addLight(spot, tilt);                                 // points elsewhere
        g3.render(m, null);
        end();
        pixel("spot misses", 32, 32, 0);
        begin(0xFF000000);
        mat.setColor(Material.EMISSIVE, 0x102030);
        g3.render(m, null);                                      // no light at all
        end();
        pixel("emissive", 32, 32, 0x102030);
        begin(0xFF000000);
        l.setScope(1);
        m.setScope(2);
        g3.addLight(l, null);
        g3.render(m, null);
        end();
        pixel("light of another scope", 32, 32, 0x102030);

        textures();
        worlds();
    }

    private static Image2D checker(int format, int size) {      // 4 fields: red, green / blue, white
        int c = format == Image2D.RGB ? 3 : 4;
        byte[] b = new byte[size * size * c];
        int[] col = { 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF };
        for (int y = 0; y < size; y++) for (int x = 0; x < size; x++) {
            int f = (y * 2 / size) * 2 + x * 2 / size, o = (y * size + x) * c;
            b[o] = (byte) (col[f] >> 16); b[o + 1] = (byte) (col[f] >> 8); b[o + 2] = (byte) col[f];
            if (c == 4) b[o + 3] = (byte) (f == 3 ? 0 : 255);
        }
        return new Image2D(format, size, size, b);
    }
    private static Mesh textured(Image2D i, int func, int color) {
        Mesh m = square(16, -50, color);
        VertexArray t = new VertexArray(4, 2, 1);                // (0, 0) is the upper left corner of the image
        t.set(0, 4, new byte[] { 0, 1, 1, 1, 0, 0, 1, 0 });
        m.getVertexBuffer().setTexCoords(0, t, 1, null);
        Texture2D x = new Texture2D(i);
        x.setBlending(func);
        m.getAppearance(0).setTexture(0, x);
        return m;
    }
    private static void fields(String what, int a, int b, int c, int d) {
        pixel(what + " upper left", 24, 24, a); pixel(what + " upper right", 40, 24, b);
        pixel(what + " lower left", 24, 40, c); pixel(what + " lower right", 40, 40, d);
    }
    private static void textures() {
        for (int size = 4; size <= 64; size *= 4) {
            begin(0xFF000000);
            g3.render(textured(checker(Image2D.RGB, size), Texture2D.FUNC_REPLACE, -1), null);
            end();
            fields("texture " + size, 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF);
        }
        begin(0xFF000000);
        g3.render(textured(checker(Image2D.RGB, 16), Texture2D.FUNC_MODULATE, 0xFF808080), null);
        end();
        fields("modulate", 0x800000, 0x008000, 0x000080, 0x808080);
        begin(0xFF404040);
        Mesh m = textured(checker(Image2D.RGBA, 32), Texture2D.FUNC_REPLACE, -1);
        CompositingMode cm = new CompositingMode();
        cm.setBlending(CompositingMode.ALPHA);
        m.getAppearance(0).setCompositingMode(cm);
        g3.render(m, null);
        end();
        fields("transparent corner", 0xFF0000, 0x00FF00, 0x0000FF, 0x404040);
        begin(0xFF404040);
        cm.setBlending(CompositingMode.REPLACE);
        cm.setAlphaThreshold(0.5f);
        g3.render(m, null);
        end();
        fields("tested corner", 0xFF0000, 0x00FF00, 0x0000FF, 0x404040);
        /* palette, transform, wrapping */
        byte[] idx = new byte[64], pal = new byte[768];
        for (int i = 0; i < 64; i++) idx[i] = (byte) ((i >> 5) * 2 + (i >> 2 & 1) + 10);
        int[] col = { 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF };
        for (int i = 0; i < 4; i++) { pal[30 + 3 * i] = (byte) (col[i] >> 16); pal[31 + 3 * i] = (byte) (col[i] >> 8); pal[32 + 3 * i] = (byte) col[i]; }
        m = textured(new Image2D(Image2D.RGB, 8, 8, idx, pal), Texture2D.FUNC_REPLACE, -1);
        begin(0xFF000000);
        g3.render(m, null);
        end();
        fields("palette", 0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF);
        Texture2D t = m.getAppearance(0).getTexture(0);
        t.setTranslation(0.5f, 0, 0);
        begin(0xFF000000);
        g3.render(m, null);
        end();
        fields("shifted, repeated", 0x00FF00, 0xFF0000, 0xFFFFFF, 0x0000FF);
        t.setTranslation(1, 0, 0);
        t.setWrapping(Texture2D.WRAP_CLAMP, Texture2D.WRAP_CLAMP);
        begin(0xFF000000);
        g3.render(m, null);
        end();
        fields("clamped", 0x00FF00, 0x00FF00, 0xFFFFFF, 0xFFFFFF);
        t.setTranslation(0, 0, 0);
        t.setScale(1, 2, 1);
        t.setWrapping(Texture2D.WRAP_REPEAT, Texture2D.WRAP_REPEAT);
        begin(0xFF000000);
        g3.render(m, null);
        end();
        pixel("scaled texture", 24, 20, 0xFF0000); pixel("scaled texture", 24, 28, 0x0000FF); pixel("scaled texture", 24, 36, 0xFF0000);
        /* a mutable image as a texture: changed between two draws of one frame */
        Image2D mu = new Image2D(Image2D.RGB, 4, 4);
        m = textured(mu, Texture2D.FUNC_REPLACE, -1);
        Mesh left = textured(mu, Texture2D.FUNC_REPLACE, -1);
        Transform lt = new Transform(), rt = new Transform();
        lt.postTranslate(-16, 0, 0); rt.postTranslate(16, 0, 0);
        begin(0xFF000000);
        g3.render(left, lt);
        mu.set(0, 0, 4, 4, new byte[48]);
        g3.render(m, rt);
        end();
        pixel("before the change", 16, 32, 0xFFFFFF); pixel("after the change", 48, 32, 0x000000);
        /* luminance, alpha */
        byte[] lum = new byte[16];
        for (int i = 0; i < 16; i++) lum[i] = (byte) 0x60;
        begin(0xFF000000);
        g3.render(textured(new Image2D(Image2D.LUMINANCE, 4, 4, lum), Texture2D.FUNC_REPLACE, -1), null);
        end();
        pixel("luminance", 32, 32, 0x606060);
        begin(0xFF0000FF);
        m = textured(new Image2D(Image2D.ALPHA, 4, 4, lum), Texture2D.FUNC_REPLACE, 0xFFFF0000);
        cm = new CompositingMode();
        cm.setBlending(CompositingMode.ALPHA);
        m.getAppearance(0).setCompositingMode(cm);
        g3.render(m, null);
        end();
        pixel("alpha texture", 32, 32, 0x60009F);
        /* perspective: the middle of a receding floor is nearer to its far end */
        begin(0xFF000000);
        Camera c = new Camera();
        c.setPerspective(90, 1, 1, 1000);
        g3.setCamera(c, null);
        VertexArray p = new VertexArray(4, 3, 2);
        p.set(0, 4, new short[] { -100, -10, -10, 100, -10, -10, -100, -10, -110, 100, -10, -110 });
        VertexBuffer v = new VertexBuffer();
        v.setPositions(p, 1, null);
        VertexArray tc = new VertexArray(4, 2, 1);
        tc.set(0, 4, new byte[] { 0, 1, 1, 1, 0, 0, 1, 0 });
        v.setTexCoords(0, tc, 1, null);
        Appearance ap = new Appearance();
        Texture2D tx = new Texture2D(checker(Image2D.RGB, 64));
        tx.setBlending(Texture2D.FUNC_REPLACE);
        ap.setTexture(0, tx);
        PolygonMode pp = new PolygonMode();
        pp.setPerspectiveCorrectionEnable(true);
        ap.setPolygonMode(pp);
        g3.render(v, strip(), ap, null);
        end();
        /* row y looks at z = -10 / ((y + 0.5 - 32) / 32): half the texture (z = -60) is at y = 37.3 */
        pixel("floor near", 20, 50, 0x0000FF); pixel("floor before the middle", 25, 39, 0x0000FF); pixel("floor behind the middle", 25, 36, 0xFF0000);
        pixel("floor right", 40, 50, 0xFFFFFF);
    }

    private static void worlds() {
        World w = new World();
        Camera c = ortho();
        Group arm = new Group();
        arm.addChild(c);
        arm.setTranslation(8, 0, 0);                             // everything moves 8 pixels to the left
        w.addChild(arm);
        w.setActiveCamera(c);
        Background b = new Background();
        b.setColor(0xFF203040);
        w.setBackground(b);
        Mesh m = square(8, -50, 0xFF00FF00), hidden = square(30, -20, 0xFFFF0000);
        hidden.setRenderingEnable(false);
        Group g = new Group();
        g.addChild(m);
        w.addChild(g);
        w.addChild(hidden);
        g3.bindTarget(img);
        g3.render(w);
        end();
        pixel("world background", 2, 60, 0x203040); pixel("world mesh", 24, 32, 0x00FF00); pixel("world mesh right", 31, 32, 0x00FF00); pixel("world edge", 33, 32, 0x203040);
        /* alpha factor and viewport */
        CompositingMode cm = new CompositingMode();
        cm.setBlending(CompositingMode.ALPHA);
        m.getAppearance(0).setCompositingMode(cm);
        g.setAlphaFactor(0.5f);
        b.setColor(0xFF000000);
        g3.bindTarget(img);
        g3.setViewport(32, 0, 32, 32);
        g3.render(w);
        end();
        pixel("alpha factor in the viewport", 44, 16, 0x008000);
        /* a sprite, scaled and not */
        begin(0xFF000000);
        Sprite3D s = new Sprite3D(false, checker(Image2D.RGB, 16), new Appearance());
        s.setTranslation(0, 0, -50);
        g3.render(s, null);
        end();
        pixel("sprite upper left", 26, 26, 0xFF0000); pixel("sprite lower right", 37, 37, 0xFFFFFF); pixel("sprite outside", 22, 32, 0);
        begin(0xFF000000);
        s = new Sprite3D(true, checker(Image2D.RGB, 6), new Appearance());      // not a power of two
        s.setTranslation(0, 0, -50);
        s.setScale(40, 40, 1);
        g3.render(s, null);
        end();
        pixel("scaled sprite", 14, 14, 0xFF0000); pixel("scaled sprite", 50, 14, 0x00FF00); pixel("scaled sprite", 50, 50, 0xFFFFFF); pixel("scaled sprite outside", 9, 32, 0);
        s.setCrop(3, 0, -3, 3);                                  // the upper right field
        begin(0xFF000000);
        g3.render(s, null);
        end();
        pixel("cropped sprite", 32, 32, 0x00FF00);
        begin(0xFF000000);
        g3.render(square(16, -20, 0xFF0000FF), null);
        g3.render(s, null);
        end();
        pixel("sprite behind a mesh", 32, 32, 0x0000FF);
        /* background image */
        b = new Background();
        b.setImage(checker(Image2D.RGB, 32));
        g3.bindTarget(img);
        g3.clear(b);
        end();
        pixel("background image", 10, 10, 0xFF0000); pixel("background image", 60, 60, 0xFFFFFF);
        b.setCrop(16, 0, 32, 32);
        b.setColor(0xFF123456);
        g3.bindTarget(img);
        g3.clear(b);
        end();
        pixel("crop", 10, 10, 0x00FF00); pixel("border", 60, 10, 0x123456);
        b.setImageMode(Background.REPEAT, Background.BORDER);
        g3.bindTarget(img);
        g3.clear(b);
        end();
        pixel("repeated", 60, 10, 0xFF0000);
        /* render order inside a frame with a depth clear in between */
        begin(0xFF000000);
        g3.render(square(16, -10, 0xFFFF0000), null);
        Background d = new Background();
        d.setColorClearEnable(false);
        g3.clear(d);
        g3.render(square(8, -90, 0xFF00FF00), null);
        end();
        pixel("depth cleared", 32, 32, 0x00FF00); pixel("the colour stays", 20, 20, 0xFF0000);
    }

    /* ---- files ---- */
    private static ByteArrayOutputStream out;
    private static void i32(int v) { out.write(v); out.write(v >> 8); out.write(v >> 16); out.write(v >> 24); }
    private static void f32(float v) { i32(Float.floatToIntBits(v)); }
    private static byte[] take() { byte[] b = out.toByteArray(); out = new ByteArrayOutputStream(); return b; }
    private static void obj(ByteArrayOutputStream to, int type) {
        byte[] b = take();
        to.write(type); to.write(b.length); to.write(b.length >> 8); to.write(b.length >> 16); to.write(b.length >> 24);
        to.write(b, 0, b.length);
    }
    private static void object3d(int id) { i32(id); i32(0); i32(0); }
    private static void section(ByteArrayOutputStream file, byte[] b) {
        ByteArrayOutputStream keep = out;
        out = new ByteArrayOutputStream();
        out.write(0); i32(b.length + 13); i32(b.length);
        byte[] h = out.toByteArray();
        file.write(h, 0, h.length);
        file.write(b, 0, b.length);
        file.write(0); file.write(0); file.write(0); file.write(0);
        out = keep;
    }
    private static void loading() throws Exception {
        ByteArrayOutputStream file = new ByteArrayOutputStream(), sec = new ByteArrayOutputStream();
        out = new ByteArrayOutputStream();
        byte[] id = { (byte) 0xAB, 'J', 'S', 'R', '1', '8', '4', (byte) 0xBB, 13, 10, 26, 10 };
        file.write(id, 0, 12);
        out.write(1); out.write(0); out.write(0); i32(0); i32(0); out.write(0);
        obj(sec, 0);
        section(file, sec.toByteArray());
        sec = new ByteArrayOutputStream();
        /* 2: positions (bytes, delta coded), 3: vertex buffer, 4: strips, 5: appearance, 6: mesh, 7: keyframes, 8: controller, 9: track, 10: group */
        object3d(20); out.write(1); out.write(3); out.write(1); out.write(4); out.write(0);
        byte[] delta = { -1, -1, 0, 2, 0, 0, -2, 2, 0, 2, 0, 0 };
        out.write(delta, 0, 12); obj(sec, 20);
        object3d(21); out.write(1); out.write(2); out.write(3); out.write(255); i32(2); f32(1); f32(2); f32(3); f32(10); i32(0); i32(0); i32(0); obj(sec, 21);
        object3d(22); out.write(129); i32(4); out.write(0); out.write(1); out.write(2); out.write(3); i32(1); i32(4); obj(sec, 11);
        object3d(23); out.write(-3); i32(0); i32(0); i32(0); i32(0); i32(0); obj(sec, 3);
        object3d(24); out.write(1); f32(1); f32(2); f32(3); f32(1); f32(1); f32(1); f32(90); f32(0); f32(1); f32(0); out.write(0);
        out.write(1); out.write(1); out.write(255); i32(-1); out.write(0); i32(3); i32(1); i32(4); i32(5); obj(sec, 14);
        object3d(25); out.write(176); out.write(193); out.write(2); i32(100); i32(0); i32(1); i32(3); i32(2);
        f32(1); f32(1); f32(1); f32(10); f32(10); f32(10);
        i32(0); for (int i = 0; i < 3; i++) { out.write(0); out.write(0); }
        i32(50); for (int i = 0; i < 3; i++) { out.write(255); out.write(255); }
        obj(sec, 19);
        object3d(26); f32(1); f32(1); i32(0); i32(0); f32(0); i32(0); obj(sec, 1);
        object3d(27); i32(7); i32(8); i32(AnimationTrack.SCALE); obj(sec, 2);
        i32(28); i32(1); i32(9); i32(0); out.write(0); out.write(0); out.write(1); out.write(1); out.write(128); i32(-1); out.write(0); i32(1); i32(6); obj(sec, 9);
        section(file, sec.toByteArray());
        byte[] data = file.toByteArray();
        Object3D[] r = Loader.load(data, 0);
        ok("roots " + r.length, r.length == 1 && r[0] instanceof Group);
        Group g = (Group) r[0];
        ok("group id", g.getUserID() == 28);
        eq("group alpha", g.getAlphaFactor(), 128 / 255f);
        Mesh m = (Mesh) g.getChild(0);
        ok("mesh id", m.getUserID() == 24 && g.find(24) == m);
        float[] v = new float[4];
        m.getTranslation(v); vec("mesh translation", v, 1, 2, 3);
        m.getOrientation(v); eq("mesh angle", v[0], 90, 0.01f);
        VertexArray a = m.getVertexBuffer().getPositions(v);
        eq("scale", v[0], 10); eq("bias", v[3], 3);
        byte[] p = new byte[12];
        a.get(0, 4, p);
        byte[] want = { -1, -1, 0, 1, -1, 0, -1, 1, 0, 1, 1, 0 };
        for (int i = 0; i < 12; i++) ok("position " + i, p[i] == want[i]);
        ok("default colour", m.getVertexBuffer().getDefaultColor() == 0xFF010203);
        ok("layer", m.getAppearance(0).getLayer() == -3);
        ok("indices", m.getIndexBuffer(0).getIndexCount() == 6);
        g.animate(25);
        g.getScale(v); vec("animated scale", v, 6, 6, 6);
        ok("track", g.getAnimationTrack(0).getUserID() == 27);
        fails("no M3G file", java.io.IOException.class, new Code() { public void run() throws Exception { Loader.load(new byte[40], 0); } });
        final byte[] cut = new byte[data.length - 30];
        System.arraycopy(data, 0, cut, 0, cut.length);
        fails("truncated file", java.io.IOException.class, new Code() { public void run() throws Exception { Loader.load(cut, 0); } });
    }

    public static void main(String[] args) {
        System.out.println("[m3gtest] start");
        javax.microedition.lcdui.Display.initScreen();
        try { transforms(); } catch (Throwable t) { bad++; System.out.println("[m3gtest] transforms: " + t); t.printStackTrace(); }
        try { animation(); } catch (Throwable t) { bad++; System.out.println("[m3gtest] animation: " + t); t.printStackTrace(); }
        try { objects(); } catch (Throwable t) { bad++; System.out.println("[m3gtest] objects: " + t); t.printStackTrace(); }
        try { picking(); } catch (Throwable t) { bad++; System.out.println("[m3gtest] picking: " + t); t.printStackTrace(); }
        try { rendering(); } catch (Throwable t) { bad++; System.out.println("[m3gtest] rendering: " + t); t.printStackTrace(); }
        try { loading(); } catch (Throwable t) { bad++; System.out.println("[m3gtest] loading: " + t); t.printStackTrace(); }
        System.out.println("[m3gtest] " + checks + " checks, " + bad + " wrong");
    }
}
