package board;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;

/* Frame-rate limit of the running game. Many games move things by a fixed step per frame and relied on
 * the phone being slow; on this player they run too fast. The limit is the user's choice, per game: hold
 * '#' for 1.5 s to go through the steps (or "!fps N" on the console). It is kept in the game's save
 * directory. No limit unless one was chosen: games that pace themselves need none. */
public final class Pace {
    private static final int[] STEPS = { 0, 30, 25, 20, 15, 12 };

    private static int fps;                     // 0 = no limit
    private static volatile int request = -1;   // set by the console (espjvm/j2me/j2me_console.cpp)
    private static long last;                   // when the previous frame was due, us
    private static String file;                 // null: not in a game

    private static String notice;
    private static long noticeUntil;

    /** A game is starting: take over the limit chosen for it. */
    public static void load() {
        file = Sys.saveDir() + "player.cfg";
        try {
            if (new File(file).exists()) {
                DataInputStream in = new DataInputStream(new FileInputStream(file));
                int n = in.readInt();
                in.close();
                if (n > 0 && n <= 60) fps = n;
            }
        } catch (Exception e) { System.out.println("[pace] cannot read " + file + ": " + e); }
        System.out.println("[pace] frame limit: " + (fps == 0 ? "none" : fps + " fps"));
    }

    public static void next() {
        if (file == null) return;
        int k = 0;
        while (k < STEPS.length && STEPS[k] != fps) k++;
        set(STEPS[k + 1 < STEPS.length ? k + 1 : 0]);
    }

    private static synchronized void set(int n) {
        if (file == null || n < 0 || n > 60) return;
        fps = n;
        notice = n == 0 ? "No FPS limit" : "Limit: " + n + " FPS";
        noticeUntil = System.currentTimeMillis() + 2000;
        System.out.println("[pace] frame limit: " + (n == 0 ? "none" : n + " fps"));
        try {
            DataOutputStream out = new DataOutputStream(new FileOutputStream(file));
            out.writeInt(n);
            out.close();
        } catch (Exception e) { System.out.println("[pace] cannot save " + file + ": " + e); }
    }

    /** What to show on top of the frame, or null. */
    public static String notice() {
        if (notice != null && System.currentTimeMillis() > noticeUntil) notice = null;
        return notice;
    }

    /** A frame was presented (on the thread that drew it): wait until the next one may start. */
    public static void frame() {
        int r = request;
        if (r >= 0) { request = -1; set(r); }
        if (fps == 0) return;
        long now = System.nanoTime() / 1000, period = 1000000 / fps, due = last + period;
        if (due > now + period) due = now;                  // (the limit was just changed)
        if (due > now) {
            last = due;
            try { Thread.sleep((due - now + 500) / 1000); } catch (InterruptedException e) {}
        }
        else last = now - due > period ? now : due;         // a little late: the next frames make up for it
    }

    private Pace() {}
}
