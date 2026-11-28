package javax.microedition.midlet;

/* Minimal MIDP MIDlet base. The launcher (default-package Main) calls startApp0()
 * to enter the MIDlet — startApp() itself is protected per the spec. */
public abstract class MIDlet {
    protected MIDlet() {}

    protected abstract void startApp() throws MIDletStateChangeException;
    protected abstract void pauseApp();
    protected abstract void destroyApp(boolean unconditional) throws MIDletStateChangeException;

    /** Launcher entry point (not part of the MIDP API). */
    public final void startApp0() throws MIDletStateChangeException { startApp(); }

    /** The MIDlet is done: return to the launcher menu (fresh VM). */
    public final void notifyDestroyed() {
        System.out.println("[MIDlet] notifyDestroyed -> launcher");
        board.Sys.exitToMenu();
    }
    public final void notifyPaused() {}
    public final void resumeRequest() {}
    public final boolean platformRequest(String url) { return false; }
    public final int checkPermission(String permission) { return 1; }

    /** Launcher hooks (not MIDP API). */
    public final void destroyApp0(boolean unconditional) throws MIDletStateChangeException { destroyApp(unconditional); }
    public final void pauseApp0() { pauseApp(); }

    /* App properties come from the suite's JAR manifest (board.Sys). */
    public final String getAppProperty(String key) { return board.Sys.appProperty(key); }
}
