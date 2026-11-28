package board;

/* Tiny frame profiler for the MIDP layer: time and call counts per drawing primitive,
 * printed every few seconds from Display.requestPaint/flush as
 *   [prof] 7.3 fps | frame 136 ms (paint 120) | drawRGB 61ms/4x | fillTri 22ms/40x | ...
 * Overhead is two System.nanoTime() calls per instrumented call. */
public final class Prof {
    /** Profiling is off unless a file named "profile" exists in <SD>/j2me/ (or /j2me on flash):
     *  even disabled-but-called, the timer calls cost the interpreter ~20% on draw-heavy games. */
    public static final boolean ON = flag();

    private static boolean flag() {
        try {
            String r = Sys.sdRoot();
            if (r != null && new java.io.File(r + "j2me/profile").exists()) return true;
            return new java.io.File("/j2me/profile").exists();
        } catch (Throwable t) { return false; }
    }

    public static final int PAINT = 0, DRAW_IMAGE = 1, DRAW_REGION = 2, REGION_XF = 3, XF_BUILD = 4,
        DRAW_RGB = 5, CREATE_RGB = 6, GET_RGB = 7, FILL_POLY = 8, FILL_RECT = 9, DRAW_LINE = 10,
        DRAW_STRING = 11, PRESENT = 12, PNG = 13, N = 14;
    private static final String[] NAMES = { "paint", "drawImage", "drawRegion", "region+xf", "xfBuild",
        "drawRGB", "createRGB", "getRGB", "fillPoly", "fillRect", "drawLine", "drawString", "present", "png" };
    private static final long[] ns = new long[N];
    private static final int[] calls = new int[N];
    private static int frames;
    private static long windowStart = System.nanoTime();

    public static long t() { return System.nanoTime(); }

    public static void add(int id, long t0) {
        ns[id] += System.nanoTime() - t0;
        calls[id]++;
    }

    /** Call once per presented frame. */
    public static void frame() {
        frames++;
        long now = System.nanoTime();
        long win = now - windowStart;
        if (win < 3000000000L) return;
        StringBuffer b = new StringBuffer("[prof] ");
        int fps10 = (int) (frames * 10000000000L / win);
        b.append(fps10 / 10).append('.').append(fps10 % 10).append(" fps | frame ")
         .append(win / 1000000 / frames).append(" ms (paint ").append(ns[PAINT] / 1000000 / frames).append(")");
        for (int i = 1; i < N; i++) {
            if (calls[i] == 0) continue;
            long msPerFrame10 = ns[i] * 10 / 1000000 / frames;
            if (msPerFrame10 < 5) continue;                    // < 0.5 ms/frame: skip
            b.append(" | ").append(NAMES[i]).append(' ').append(msPerFrame10 / 10).append('.').append(msPerFrame10 % 10)
             .append("ms/").append(calls[i] / frames).append('x');
        }
        System.out.println(b.toString());
        for (int i = 0; i < N; i++) { ns[i] = 0; calls[i] = 0; }
        frames = 0;
        windowStart = now;
    }

    private Prof() {}
}
