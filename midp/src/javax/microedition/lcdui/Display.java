package javax.microedition.lcdui;

import board.Lcd;

/* MIDP Display + the (synchronous) paint pump. One screen-sized RGB565 buffer is shared
 * by all paints; repaint() renders the current Canvas into it and pushes it to the panel
 * via Lcd.present(). No render thread for v1 — the game's own loop thread calls repaint(). */
public class Display {
    private static Display instance;

    private static int sw, sh;
    private static byte[] screenBuf;
    private static Graphics screenGfx;

    private Displayable current;

    private Display() {}

    /** Launcher boot: bring up the LCD and the screen framebuffer. (Not MIDP API.) */
    public static synchronized void initScreen() {
        if (screenBuf != null) return;
        Lcd.init();
        sw = Lcd.width();
        sh = Lcd.height();
        screenBuf = board.Pix.newScreen(sw * sh * 2);
        screenGfx = new Graphics(sw, sh, screenBuf);
        if (instance == null) instance = new Display();
        startInputFallback();
    }

    /* ---- input: on-screen keypad (board.Touch) -> current Displayable ----
     * Normally pumped by the game's own thread from repaint()/flushGraphics(). Games that only
     * repaint in reaction to a key would never get one that way, so a low-key thread pumps too
     * whenever the render path has been quiet for a while. A transition is delivered once. */
    private static final Object INPUT = new Object();
    private static final int NONE = -1000;              // no key (-1 is the joystick's "up")
    private static int touchPrev = NONE;
    private static volatile long lastPump;

    public static void pumpInput() {
        lastPump = System.currentTimeMillis();
        pump();
    }

    /* Some Nokia builds ignore the digits and want the joystick (-1 ... -5). Holding '*' for 1.5 s turns 2 4 6 8 5
     * into the joystick, and back; kept per game (board.Pace). */
    private static long starSince;
    private static long poundSince;
    private static int map(int key) {
        if (key == '#') {                               // hold '#': next frame-rate limit (board.Pace)
            long now = System.currentTimeMillis();
            if (poundSince == 0) poundSince = now;
            else if (now - poundSince > 1500) { board.Pace.next(); poundSince = now; }
        }
        else poundSince = 0;
        if (key == '*') {
            long now = System.currentTimeMillis();
            if (starSince == 0) starSince = now;
            else if (starSince > 0 && now - starSince > 1500) {
                board.Pace.toggleJoystick();
                starSince = -1;                         // once per press
            }
        }
        else starSince = 0;
        if (!board.Pace.joystick()) return key;
        switch (key) {
            case '2': return -1;
            case '8': return -2;
            case '4': return -3;
            case '6': return -4;
            case '5': return -5;
            default: return key;
        }
    }
    private static void pump() {
        int cur = board.Touch.poll();
        cur = map(cur == -1 ? NONE : cur);
        int prev;
        synchronized (INPUT) {
            if (cur == touchPrev) return;
            prev = touchPrev;
            touchPrev = cur;
        }
        Displayable d = instance == null ? null : instance.current;
        if (d == null) return;
        if (prev != NONE) deliver(d, prev, false);
        if (cur != NONE) deliver(d, cur, true);
    }

    private static void deliver(Displayable d, int key, boolean down) {
        /* soft keys run the screen's Commands unless it is a full-screen Canvas (Nokia rule) */
        if ((key == -6 || key == -7) && !(d instanceof Canvas && ((Canvas) d).isFullScreen())
                && d.softCommand(key == -6) != null) {
            if (down) d.fireSoftKey(key == -6);
            return;
        }
        if (d instanceof Canvas) {
            Canvas c = (Canvas) d;
            if (down) c.__keyPressed(key); else c.__keyReleased(key);
        }
    }

    private static boolean inputThread;
    private static void startInputFallback() {
        if (inputThread) return;
        inputThread = true;
        Thread t = new Thread() {
            public void run() {
                while (true) {
                    try { Thread.sleep(40); } catch (InterruptedException e) {}
                    if (System.currentTimeMillis() - lastPump > 150) {
                        try { pump(); } catch (Throwable e) { e.printStackTrace(); }
                    }
                    presentIdleNote();
                    checkStall();
                }
            }
        };
        t.start();
    }

    public static Display getDisplay(javax.microedition.midlet.MIDlet m) {
        if (instance == null) instance = new Display();
        return instance;
    }

    public void setCurrent(Displayable d) {
        System.out.println("[setCurrent] " + (d == null ? "null" : d.getClass().getName()));
        current = d;
        if (d instanceof Canvas) {
            ((Canvas) d).showNotify();
            requestPaint((Canvas) d);
        }
    }
    public void setCurrent(Alert alert, Displayable next) {
        /* No alert UI yet — go straight to the next displayable. */
        setCurrent(next);
    }
    public Displayable getCurrent() { return current; }

    public boolean isColor() { return true; }
    public int numColors() { return 65536; }
    public int numAlphaLevels() { return 1; }
    public void callSerially(Runnable r) { if (r != null) r.run(); }
    public boolean flashBacklight(int ms) { return false; }
    public boolean vibrate(int ms) { return false; }

    /* Show the frame, with the player's own message on top if there is one: what it covers is put back,
     * games that do not redraw everything must not find it in their picture. */
    private static Graphics noteGfx;
    private static byte[] noteSave;
    private static void present() {
        String s = board.Pace.notice();
        if (s == null) { Lcd.present(screenBuf); return; }
        if (noteGfx == null) noteGfx = new Graphics(sw, sh, screenBuf);
        Font f = noteFont();
        int w = Math.min(sw, f.stringWidth(s) + 10), h = f.getHeight() + 4, row = w * 2;
        if (noteSave == null || noteSave.length < row * h) noteSave = new byte[row * h];
        for (int y = 0; y < h; y++) System.arraycopy(screenBuf, y * sw * 2, noteSave, y * row, row);
        drawNote(noteGfx, s, w, h);
        Lcd.present(screenBuf);
        for (int y = 0; y < h; y++) System.arraycopy(noteSave, y * row, screenBuf, y * sw * 2, row);
    }
    private static Font noteFont() { return Font.getFont(Font.FACE_SYSTEM, Font.STYLE_BOLD, Font.SIZE_SMALL); }
    private static void drawNote(Graphics g, String s, int w, int h) {
        g.reset();
        g.setColor(0x000000);
        g.fillRect(0, 0, w, h);
        g.setColor(0xFFFF00);
        g.setFont(noteFont());
        g.drawString(s, 5, 2, Graphics.TOP | Graphics.LEFT);
    }

    /* A game that waits for a key draws nothing, so it would neither show the player's message nor take it away
     * again: show its last frame with the message (drawn on a copy, the game's buffer is not touched), and once more
     * without it. Not for games that flush frames themselves (GameCanvas.flushGraphics, on their own thread, without
     * this lock): they hardly ever wait, and two presents at once must not happen. */
    private static String idleNote;
    private static byte[] idleBuf;
    private static Graphics idleGfx;
    private static synchronized void presentIdleNote() {
        if (screenBuf == null || flushCount > 0 || paintCount == 0) return;
        if (System.currentTimeMillis() - lastFrame < 300) { idleNote = null; return; }    // it shows the message itself
        String s = board.Pace.notice();
        if (s == idleNote) return;
        idleNote = s;
        if (s == null) { Lcd.present(screenBuf); return; }
        if (idleBuf == null) { idleBuf = new byte[screenBuf.length]; idleGfx = new Graphics(sw, sh, idleBuf); }
        System.arraycopy(screenBuf, 0, idleBuf, 0, screenBuf.length);
        Font f = noteFont();
        drawNote(idleGfx, s, Math.min(sw, f.stringWidth(s) + 10), f.getHeight() + 4);
        Lcd.present(idleBuf);
    }

    /* ---- GameCanvas hooks: shared screen framebuffer + present ---- */
    private static long flushCount = 0;
    private static volatile long lastFlush;
    public static Graphics gameGraphics() { return screenGfx; }
    public static void flush() {
        if (screenBuf == null) return;
        long q0 = board.Prof.ON ? board.Prof.t() : 0;
        present();
        if (board.Prof.ON) board.Prof.add(board.Prof.PRESENT, q0);
        board.Prof.frame();
        lastFlush = System.currentTimeMillis();
        if ((flushCount++ % 300) == 0) System.out.println("flush #" + flushCount);
        board.Audio.pump();      // media events (END_OF_MEDIA) on the game thread, once per frame
    }

    /* ---- internal pump ---- */
    static int screenWidth()  { return sw; }
    static int screenHeight() { return sh; }
    static Displayable currentShown() { return instance == null ? null : instance.current; }

    private static int paintCount = 0;
    private static volatile long lastFrame = System.currentTimeMillis();
    static synchronized void requestPaint(Canvas c) {
        if (screenGfx == null || c == null) return;
        long t0 = System.currentTimeMillis();
        long p0 = board.Prof.ON ? board.Prof.t() : 0;
        screenGfx.reset();
        c.paint(screenGfx);
        if (board.Prof.ON) board.Prof.add(board.Prof.PAINT, p0);
        long q0 = board.Prof.ON ? board.Prof.t() : 0;
        present();
        if (board.Prof.ON) board.Prof.add(board.Prof.PRESENT, q0);
        board.Prof.frame();
        long t1 = System.currentTimeMillis();
        lastFrame = t1;
        if (t1 - t0 > 1000) System.out.println("[paint] slow paint: " + (t1 - t0) + " ms");
        if ((paintCount++ % 100) == 0)
            System.out.println("paint #" + paintCount);
    }

    /* Watchdog (from the fallback input thread): report when the game stops presenting frames. */
    private static long lastStallReport;
    static void checkStall() {
        long now = System.currentTimeMillis();
        long last = Math.max(lastFrame, lastFlush);
        if (now - last > 5000 && now - lastStallReport > 5000) {
            lastStallReport = now;
            System.out.println("[stall] no frame for " + ((now - last) / 1000) + " s; paints=" + paintCount
                + " flushes=" + flushCount + " last resource=" + Class.lastResource);
            if (now - last < 11000 || (now - last) % 30000 < 5000) board.Sys.dumpThreads();
        }
    }
}
