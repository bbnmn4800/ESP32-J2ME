package board;

/* Frame profiler for the MIDP layer. Level comes from the serial console (!prof N, kept in NVS)
 * or a file "profile" in <SD>/j2me/ (level 2):
 *   1  "[prof] 14.2 fps | frame 70 ms (paint 52) | gc 3"          every 3 s
 *   2  + time and calls per drawing primitive ("| drawImage 12.1ms/600x | ...")
 * Level 2 costs two System.nanoTime() calls per instrumented call. */
public final class Prof {
    public static final int PAINT = 0, DRAW_IMAGE = 1, DRAW_REGION = 2, REGION_XF = 3, XF_BUILD = 4,
        DRAW_RGB = 5, CREATE_RGB = 6, GET_RGB = 7, FILL_POLY = 8, FILL_RECT = 9, DRAW_LINE = 10,
        DRAW_STRING = 11, PRESENT = 12, PNG = 13, N = 14;
    private static final String[] NAMES = { "paint", "drawImage", "drawRegion", "region+xf", "xfBuild",
        "drawRGB", "createRGB", "getRGB", "fillPoly", "fillRect", "drawLine", "drawString", "present", "png" };

    /** Per-call timing enabled (level 2). Call sites test this before timing. */
    public static boolean ON;
    private static int level = initialLevel();

    private static final long[] ns = new long[N];
    private static final int[] calls = new int[N];
    private static int frames;
    private static long windowStart = System.nanoTime(), lastPoll = windowStart;

    private static int initialLevel() {
        int l = 0;
        try { l = Sys.profLevel(); } catch (Throwable t) {}
        try {
            String r = Sys.sdRoot();
            if ((r != null && new java.io.File(r + "j2me/profile").exists()) || new java.io.File("/j2me/profile").exists()) l = 2;
        } catch (Throwable t) {}
        ON = l >= 2;
        return l;
    }

    public static long t() { return System.nanoTime(); }

    public static void add(int id, long t0) {
        ns[id] += System.nanoTime() - t0;
        calls[id]++;
    }

    /** Call once per presented frame (cheap at level 0: one counter + one timer read). */
    public static void frame() {
        frames++;
        long now = System.nanoTime();
        if (now - lastPoll > 1000000000L) {                 // follow !prof changes once a second
            lastPoll = now;
            int l = Sys.profLevel();
            if (l != level) { level = l; ON = l >= 2; reset(now); return; }
        }
        if (level == 0) { if (frames > 1000000) frames = 0; return; }
        long win = now - windowStart;
        if (win < 3000000000L) return;
        StringBuffer b = new StringBuffer("[prof] ");
        int fps10 = (int) (frames * 10000000000L / win);
        b.append(fps10 / 10).append('.').append(fps10 % 10).append(" fps | frame ").append(win / 1000000 / frames).append(" ms");
        if (ON) {
            b.append(" (paint ").append(ns[PAINT] / 1000000 / frames).append(")");
            for (int i = 1; i < N; i++) {
                if (calls[i] == 0) continue;
                long msPerFrame10 = ns[i] * 10 / 1000000 / frames;
                if (msPerFrame10 < 5) continue;
                b.append(" | ").append(NAMES[i]).append(' ').append(msPerFrame10 / 10).append('.').append(msPerFrame10 % 10)
                 .append("ms/").append(calls[i] / frames).append('x');
            }
        }
        System.out.println(b.toString());
        reset(now);
    }

    private static void reset(long now) {
        for (int i = 0; i < N; i++) { ns[i] = 0; calls[i] = 0; }
        frames = 0;
        windowStart = now;
    }

    private Prof() {}
}
