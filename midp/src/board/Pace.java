package board;

import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;

/* The player's settings for the running game, kept in its save directory (player.cfg), both the user's choice:
 * - Frame-rate limit. Many games move things by a fixed step per frame and relied on the phone being slow; on this
 *   player they run too fast. Hold '#' for 1.5 s to go through the steps (or "!fps N" on the console). No limit
 *   unless one was chosen: games that pace themselves need none.
 * - Joystick keys. Some Nokia builds ignore the digits and only take the joystick (-1 ... -5); the keypad has no
 *   joystick, so holding '*' for 1.5 s turns 2 4 6 8 5 into it, and back. */
public final class Pace {
    private static final int[] STEPS = { 0, 30, 25, 20, 15, 12 };

    private static int fps;                     // 0 = no limit
    private static volatile boolean joystick;   // 2 4 6 8 5 send the joystick's key codes
    private static volatile int request = -1;   // set by the console (espjvm/j2me/j2me_console.cpp)
    private static long last;                   // when the previous frame was due, us
    private static String file;                 // null: not in a game

    private static String notice;
    private static long noticeUntil;

    /** A game is starting: take over what was chosen for it. */
    public static void load() {
        file = Sys.saveDir() + "player.cfg";
        try {
            if (new File(file).exists()) {
                DataInputStream in = new DataInputStream(new FileInputStream(file));
                int n = in.readInt();
                int flags = 0;
                try { flags = in.readInt(); } catch (java.io.EOFException e) {}     // (older files: the limit only)
                in.close();
                if (n > 0 && n <= 60) fps = n;
                joystick = (flags & 1) != 0;
            }
        } catch (Exception e) { System.out.println("[pace] cannot read " + file + ": " + e); }
        System.out.println("[pace] frame limit: " + (fps == 0 ? "none" : fps + " fps"));
        if (joystick) {
            System.out.println("[keys] 2 4 6 8 5 = joystick");
            show("2 4 6 8 5 = joystick", 4000);
        }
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
        show(n == 0 ? "No FPS limit" : "Limit: " + n + " FPS", 2000);
        System.out.println("[pace] frame limit: " + (n == 0 ? "none" : n + " fps"));
        save();
    }

    /** Do 2 4 6 8 5 send the joystick's key codes (-1 ... -5)? */
    public static boolean joystick() { return joystick; }

    public static synchronized void toggleJoystick() {
        joystick = !joystick;
        System.out.println("[keys] 2 4 6 8 5 = " + (joystick ? "joystick" : "digits"));
        show(joystick ? "2 4 6 8 5 = joystick" : "2 4 6 8 5 = digits", 2000);
        if (file != null) save();                       // (in the launcher: until the next start only)
    }

    private static void save() {
        try {
            DataOutputStream out = new DataOutputStream(new FileOutputStream(file));
            out.writeInt(fps);
            out.writeInt(joystick ? 1 : 0);
            out.close();
        } catch (Exception e) { System.out.println("[pace] cannot save " + file + ": " + e); }
    }

    private static int noticeMs;

    private static void show(String s, int ms) {
        noticeMs = ms;
        noticeUntil = 0;                                // counted from when it is first on screen
        notice = s;
    }

    /** What to show on top of the frame, or null. */
    public static String notice() {
        if (notice == null) return null;
        long now = System.currentTimeMillis();
        if (noticeUntil == 0) noticeUntil = now + noticeMs;
        else if (now > noticeUntil) notice = null;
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
