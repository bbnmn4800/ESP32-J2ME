package j2me;

import java.util.Hashtable;
import java.util.Vector;
import javax.microedition.lcdui.Display;
import javax.microedition.lcdui.Font;
import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;
import javax.microedition.lcdui.game.GameCanvas;

/* Game picker: lists the JARs in <SD>/games/ (name, vendor, version and icon from each
 * manifest) plus the built-in app on the internal flash, and launches the chosen one. Runs
 * as main class of midp.jar (espjvm/j2me/j2me_boot.cpp); launching restarts the chip so the
 * game gets a fresh VM.
 *
 * Keys: 2/8 move, 4/6 page, 5 or the left soft key start, * rescans the card. */
public class Launcher extends GameCanvas {
    private static final int BG = 0x0F141B, BAR = 0x1B2430, SEL = 0x2563C9, TEXT = 0xFFFFFF,
                             DIM = 0x9AA6B5, WARN = 0xFFB547;
    private static final int ROW_H = 44;

    static final class Entry {
        String path, name, info;
        Image icon;
    }

    private final Vector<Entry> items = new Vector<>();
    private int sel, top;
    private String message;
    private long messageUntil;
    private volatile int pending = 0;       // key to handle on the loop
    private int heldKey = 0;
    private long heldSince, lastRepeat;

    public static void main(String[] args) {
        System.out.println("[Launcher] start");
        Display.initScreen();
        board.Touch.init();
        Launcher l = new Launcher();
        Display.getDisplay(null).setCurrent(l);
        l.run();
    }

    private Launcher() {
        super(false);
        setFullScreenMode(true);
        String m = board.Sys.bootMessage();
        if (m != null) { message = m; messageUntil = System.currentTimeMillis() + 8000; }
    }

    /* ---- scanning ---- */
    private String cardInfo = "";

    private void scan() {
        items.removeAllElements();
        String root = board.Sys.sdRoot();
        System.out.println("[Launcher] sdRoot=" + root);
        cardInfo = root == null ? "no SD card mounted" : "";
        if (root != null) {
            /* /games is the place; jars in the card's root folder, and one folder down in either, count too */
            int found = scanDir(root + "games", "/games", true);
            found += scanDir(root.substring(0, root.length() - 1), "/", true);
            cardInfo = found + " game(s) on the card";
        }
        if (new java.io.File("/FlintApp.jar").exists()) {
            Entry e = new Entry();
            e.path = "builtin";
            e.name = "Built-in app";
            e.info = "internal flash (FlintApp.jar)";
            items.addElement(e);
        }
        String last = readLast();
        sel = 0;
        for (int i = 0; i < items.size(); i++) if (items.elementAt(i).path.equals(last)) sel = i;
        top = 0;
    }

    private int scanDir(String dir, String label, boolean folders) {
        String[] names = new java.io.File(dir).list();
        System.out.println("[Launcher] list " + dir + " -> " + (names == null ? "null" : names.length + " entries"));
        if (names == null) return 0;
        sort(names);
        int n = 0;
        for (int i = 0; i < names.length; i++) {
            String f = names[i];
            System.out.println("[Launcher]   " + label + " " + f);
            if (f == null) continue;
            String path = dir + "/" + f;
            if (!f.toLowerCase().endsWith(".jar")) {
                boolean ours = label.equals("/") && (f.equals("games") || f.equals("j2me") || f.equals("saves"));
                if (folders && !ours && f.indexOf('.') != 0 && new java.io.File(path).isDirectory()) n += scanDir(path, f, false);
                continue;
            }
            drawStatus("Reading " + f + " ...");
            items.addElement(describe(path, f));
            n++;
        }
        return n;
    }

    private static Entry describe(String path, String fileName) {
        Entry e = new Entry();
        e.path = path;
        byte[] mf = board.Sys.readJarEntry(path, "META-INF/MANIFEST.MF");
        Hashtable<String, String> p = board.Sys.parseManifest(mf);
        String name = p.get("MIDlet-Name");
        e.name = name != null ? name : fileName.substring(0, fileName.length() - 4);
        String vendor = p.get("MIDlet-Vendor"), ver = p.get("MIDlet-Version");
        if (mf == null) e.info = "not a valid JAR";
        else if (p.get("MIDlet-1") == null) e.info = "no MIDlet in this JAR";
        else e.info = (vendor != null ? vendor : "") + (ver != null ? "  v" + ver : "");
        String icon = p.get("MIDlet-Icon");
        String m1 = p.get("MIDlet-1");
        if (m1 != null) {
            int a = m1.indexOf(','), b = a < 0 ? -1 : m1.indexOf(',', a + 1);
            if (a >= 0 && b > a) { String ic = m1.substring(a + 1, b).trim(); if (ic.length() > 0) icon = ic; }
        }
        if (icon != null) {
            if (icon.startsWith("/")) icon = icon.substring(1);
            byte[] png = board.Sys.readJarEntry(path, icon);
            if (png != null) {
                try {
                    Image img = Image.createImage(png, 0, png.length);
                    if (img.getWidth() <= 40 && img.getHeight() <= 40) e.icon = img;
                } catch (Throwable t) {}
            }
        }
        return e;
    }

    private static void sort(String[] a) {
        for (int i = 1; i < a.length; i++) {
            String k = a[i];
            int j = i - 1;
            while (j >= 0 && a[j].toLowerCase().compareTo(k.toLowerCase()) > 0) { a[j + 1] = a[j]; j--; }
            a[j + 1] = k;
        }
    }

    /* last started game, so the cursor starts there */
    private static String lastFile() {
        String r = board.Sys.sdRoot();
        return (r != null ? r : "/") + "j2me/last.txt";
    }
    private static String readLast() {
        try {
            java.io.FileInputStream in = new java.io.FileInputStream(lastFile());
            String s = new String(in.readAllBytes(), "UTF-8");
            in.close();
            return s.trim();
        } catch (Exception e) { return ""; }
    }
    private static void writeLast(String path) {
        try {
            board.Sys.mkdirs(lastFile().substring(0, lastFile().lastIndexOf('/') + 1));
            java.io.FileOutputStream out = new java.io.FileOutputStream(lastFile());
            out.write(path.getBytes());
            out.close();
        } catch (Exception e) {}
    }

    /* ---- input ---- */
    protected void keyPressed(int k) { pending = k; heldKey = k; heldSince = lastRepeat = System.currentTimeMillis(); }
    protected void keyReleased(int k) { if (k == heldKey) heldKey = 0; }

    private void handle(int k) {
        int n = items.size();
        switch (k) {
            case '2': if (n > 0) sel = (sel + n - 1) % n; break;
            case '8': if (n > 0) sel = (sel + 1) % n; break;
            case '4': sel = Math.max(0, sel - visibleRows()); break;
            case '6': sel = Math.min(Math.max(0, n - 1), sel + visibleRows()); break;
            case '*': scan(); break;
            case '5': case -6: case -5: start(); break;
            default: break;
        }
    }

    private void start() {
        if (items.isEmpty()) return;
        Entry e = items.elementAt(sel);
        if (e.path.equals("builtin")) { writeLast(e.path); board.Sys.launch("builtin"); return; }
        drawStatus("Preparing " + e.name + " ...");
        String err = board.Sys.prepare(e.path);
        if (err != null) {
            message = "Cannot start: " + err;
            messageUntil = System.currentTimeMillis() + 8000;
            return;
        }
        writeLast(e.path);
        drawStatus("Starting " + e.name + " ...");
        board.Sys.launch(e.path);
    }

    /* ---- drawing ---- */
    private int visibleRows() { return Math.max(1, (getHeight() - 24 - 22) / ROW_H); }

    private void run() {
        scan();
        while (true) {
            int k = pending;
            if (k != 0) { pending = 0; handle(k); }
            long now = System.currentTimeMillis();
            if (heldKey != 0 && now - heldSince > 450 && now - lastRepeat > 90
                    && (heldKey == '2' || heldKey == '8')) {
                lastRepeat = now;
                handle(heldKey);
            }
            render();
            flushGraphics();               // also delivers touch keys (Display.pumpInput)
            try { Thread.sleep(30); } catch (InterruptedException e) {}
        }
    }

    private void render() {
        Graphics g = getGraphics();
        int W = getWidth(), H = getHeight();
        Font big = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_BOLD, Font.SIZE_MEDIUM);
        Font small = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL);
        g.setClip(0, 0, W, H);
        g.setColor(BG);
        g.fillRect(0, 0, W, H);

        /* title bar */
        g.setColor(BAR);
        g.fillRect(0, 0, W, 24);
        g.setColor(TEXT);
        g.setFont(big);
        g.drawString("Games", 6, 12 - big.getHeight() / 2, Graphics.LEFT | Graphics.TOP);
        g.setFont(small);
        g.setColor(DIM);
        String sd = cardInfo;
        g.drawString(sd, W - 6, 12 - small.getHeight() / 2, Graphics.RIGHT | Graphics.TOP);

        int listTop = 24, listBottom = H - 22;
        int rows = visibleRows();
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;

        if (items.isEmpty()) {
            g.setColor(TEXT);
            g.setFont(big);
            String[] lines = board.Sys.sdRoot() == null
                ? new String[] { "No SD card found.", "", "Insert a FAT32 microSD card", "with your .jar games in", "the folder  /games", "and reset the board." }
                : new String[] { "SD card OK, no games.", "", "Copy .jar files into", "the folder  /games", "on the SD card, then", "press * to rescan." };
            int y = listTop + 30;
            for (int i = 0; i < lines.length; i++) {
                g.drawString(lines[i], W / 2, y, Graphics.HCENTER | Graphics.TOP);
                y += big.getHeight() + 2;
            }
        }

        for (int r = 0; r < rows && top + r < items.size(); r++) {
            Entry e = items.elementAt(top + r);
            int y = listTop + r * ROW_H;
            boolean s = top + r == sel;
            if (s) { g.setColor(SEL); g.fillRect(0, y, W, ROW_H); }
            int tx = 8;
            if (e.icon != null) {
                g.drawImage(e.icon, 6 + (36 - e.icon.getWidth()) / 2, y + (ROW_H - e.icon.getHeight()) / 2, Graphics.LEFT | Graphics.TOP);
                tx = 46;
            }
            g.setClip(tx, y, W - tx - 4, ROW_H);
            g.setFont(big);
            g.setColor(TEXT);
            g.drawString(e.name, tx, y + 5, Graphics.LEFT | Graphics.TOP);
            g.setFont(small);
            g.setColor(s ? 0xDCE6F5 : DIM);
            g.drawString(e.info, tx, y + 7 + big.getHeight(), Graphics.LEFT | Graphics.TOP);
            g.setClip(0, 0, W, H);
            g.setColor(BAR);
            g.fillRect(0, y + ROW_H - 1, W, 1);
        }
        /* scroll hint */
        if (items.size() > rows) {
            int barH = Math.max(12, (listBottom - listTop) * rows / items.size());
            int barY = listTop + (listBottom - listTop - barH) * top / Math.max(1, items.size() - rows);
            g.setColor(DIM);
            g.fillRect(W - 3, barY, 2, barH);
        }

        /* bottom bar: message or key help */
        g.setColor(BAR);
        g.fillRect(0, H - 22, W, 22);
        g.setFont(small);
        if (message != null && System.currentTimeMillis() < messageUntil) {
            g.setColor(WARN);
            g.drawString(message, 6, H - 11 - small.getHeight() / 2, Graphics.LEFT | Graphics.TOP);
        } else {
            g.setColor(DIM);
            g.drawString("2/8 choose   5 / OK start   * rescan", W / 2, H - 11 - small.getHeight() / 2, Graphics.HCENTER | Graphics.TOP);
        }
    }

    private void drawStatus(String s) {
        Graphics g = getGraphics();
        int W = getWidth(), H = getHeight();
        Font f = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL);
        g.setClip(0, 0, W, H);
        g.setColor(BAR);
        g.fillRect(0, H - 22, W, 22);
        g.setColor(TEXT);
        g.setFont(f);
        g.drawString(s, 6, H - 11 - f.getHeight() / 2, Graphics.LEFT | Graphics.TOP);
        Display.flush();
    }

    /** Full-screen message (used by GameBoot when a game cannot start). */
    public static void showMessage(String title, String text) {
        Graphics g = Display.gameGraphics();
        if (g == null) return;
        int W = 240, H = 320;
        g.setClip(0, 0, W, H);
        g.setColor(BG);
        g.fillRect(0, 0, W, H);
        Font b = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_BOLD, Font.SIZE_MEDIUM);
        Font f = Font.getFont(Font.FACE_SYSTEM, Font.STYLE_PLAIN, Font.SIZE_SMALL);
        g.setColor(WARN);
        g.setFont(b);
        g.drawString(title, 8, 12, Graphics.LEFT | Graphics.TOP);
        g.setColor(TEXT);
        g.setFont(f);
        int y = 16 + b.getHeight();
        /* word wrap */
        String line = "";
        String rest = text == null ? "" : text;
        while (rest.length() > 0 && y < H - 30) {
            int sp = rest.indexOf(' ');
            String word = sp < 0 ? rest : rest.substring(0, sp + 1);
            rest = sp < 0 ? "" : rest.substring(sp + 1);
            if (f.stringWidth(line + word) > W - 16 && line.length() > 0) {
                g.drawString(line, 8, y, Graphics.LEFT | Graphics.TOP);
                y += f.getHeight();
                line = "";
            }
            line += word;
        }
        if (line.length() > 0) g.drawString(line, 8, y, Graphics.LEFT | Graphics.TOP);
        g.setColor(DIM);
        g.drawString("Returning to the menu ...", 8, H - 24, Graphics.LEFT | Graphics.TOP);
        Display.flush();
    }
}
