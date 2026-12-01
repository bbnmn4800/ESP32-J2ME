package j2me;

import javax.microedition.lcdui.Display;
import javax.microedition.midlet.MIDlet;

/* Main class for a game picked in the launcher. The VM runs the game's (uncompressed cache)
 * jar as program with this class as entry point (espjvm/j2me/j2me_boot.cpp); the MIDlet class
 * comes from the manifest's MIDlet-1 attribute ("Name, icon, class"). */
public class GameBoot {
    public static void main(String[] args) {
        String jar = board.Sys.gameJar();
        System.out.println("[GameBoot] " + jar);
        Display.initScreen();
        board.Touch.init();

        String cls = midletClass();
        if (cls == null) { fail("No MIDlet-1 entry in the manifest"); return; }
        System.out.println("[GameBoot] MIDlet " + cls + ", saves in " + board.Sys.saveDir());

        board.Pace.load();

        MIDlet m;
        try {
            m = (MIDlet) Class.forName(cls).newInstance();
        } catch (Throwable t) {
            report(t);
            fail("Cannot create " + cls + ": " + t);
            return;
        }
        try {
            m.startApp0();
        } catch (Throwable t) {
            report(t);
            fail("startApp failed: " + t);
            return;
        }
        System.out.println("[GameBoot] startApp returned");
        while (true) {
            try { Thread.sleep(1000); } catch (InterruptedException e) {}
        }
    }

    private static void report(Throwable t) {
        System.out.println("[GameBoot] EXCEPTION " + t.getClass().getName() + ": " + t.getMessage());
        Throwable c = t.getCause();
        if (c != null) System.out.println("[GameBoot]   caused by " + c.getClass().getName() + ": " + c.getMessage());
        t.printStackTrace();
    }

    static String midletClass() {
        String v = board.Sys.appProperty("MIDlet-1");
        if (v == null) return null;
        int a = v.indexOf(','), b = a < 0 ? -1 : v.indexOf(',', a + 1);
        String c = (b < 0 ? v : v.substring(b + 1)).trim();
        return c.length() == 0 ? null : c;
    }

    /* Show the error on screen for a while, then go back to the menu. */
    private static void fail(String msg) {
        System.out.println("[GameBoot] " + msg);
        Launcher.showMessage("Game failed to start", msg);
        try { Thread.sleep(6000); } catch (InterruptedException e) {}
        board.Sys.exitToMenu();
    }
}
