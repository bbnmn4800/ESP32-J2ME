package board;

import java.util.Hashtable;

/* J2ME player services (natives in espjvm/j2me/j2me_boot.cpp): SD card, launching games, jar
 * entries, plus the running MIDlet suite's manifest and its save-data directory. */
public final class Sys {
    /** "1:/" when an SD card is mounted, else null. */
    public static native String sdRoot();
    /** Original path of the running game's jar (null in the launcher / built-in app). */
    public static native String gameJar();
    /** Message for the launcher from the boot code (crash, failed start), or null. */
    public static native String runArg();        // extra word of the console's !run command, or null
    public static native String bootMessage();
    /** One entry of any jar, inflated (e.g. "META-INF/MANIFEST.MF"), or null. */
    public static native byte[] readJarEntry(String jar, String entry);
    /** Unpack the jar into the uncompressed cache the VM runs from. null = OK, else error text. */
    public static native String prepare(String jar);
    /** Restart into the given game. Does not return. */
    public static native void launch(String jar);
    /** Restart into the launcher menu. Does not return. */
    public static native void exitToMenu();
    /** Diagnostics: print every Java thread's call stack to the console. */
    public static native void dumpThreads();
    /** Profiler level set from the serial console (!prof): 0 off, 1 fps, 2 fps + breakdown. */
    public static native int profLevel();
    /** Print and reset the VM counters (allocation, GC, lookups...) with a label. */
    public static native void vmstat(String label);

    /* ---- manifest of the running suite ---- */
    private static Hashtable<String, String> props;

    public static Hashtable<String, String> parseManifest(byte[] mf) {
        Hashtable<String, String> p = new Hashtable<>();
        if (mf == null) return p;
        String s;
        try { s = new String(mf, "UTF-8"); } catch (Exception e) { s = new String(mf); }
        String lastKey = null;
        int start = 0;
        while (start < s.length()) {
            int nl = s.indexOf('\n', start);
            if (nl < 0) nl = s.length();
            String line = s.substring(start, nl);
            if (line.endsWith("\r")) line = line.substring(0, line.length() - 1);
            start = nl + 1;
            if (line.startsWith(" ") && lastKey != null) {          // manifest continuation line
                p.put(lastKey, p.get(lastKey) + line.substring(1));
                continue;
            }
            int colon = line.indexOf(':');
            if (colon > 0) {
                lastKey = line.substring(0, colon).trim();
                p.put(lastKey, line.substring(colon + 1).trim());
            }
        }
        return p;
    }

    /** Property of the running MIDlet suite (JAR manifest). */
    public static synchronized String appProperty(String key) {
        if (props == null) {
            byte[] mf = null;
            try {
                java.io.InputStream in = Sys.class.getResourceAsStream("/META-INF/MANIFEST.MF");
                if (in == null) in = Sys.class.getResourceAsStream("/MANIFEST.MF");   // built-in app
                if (in != null) { mf = in.readAllBytes(); in.close(); }
            } catch (Exception e) {}
            props = parseManifest(mf);
        }
        return key == null ? null : props.get(key);
    }

    /* ---- save data: <sd>saves/<suite>/ (or /saves/<suite>/ on the internal flash) ---- */
    private static String saveDir;

    public static String safeName(String s) {
        if (s == null || s.length() == 0) return "_";
        StringBuffer b = new StringBuffer();
        boolean changed = false;
        for (int i = 0; i < s.length() && b.length() < 48; i++) {
            char c = s.charAt(i);
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.')
                b.append(c);
            else { b.append('_'); changed = true; }
        }
        if (changed || s.length() > 48) b.append('_').append(Integer.toHexString(s.hashCode()));
        return b.toString();
    }

    public static synchronized String saveDir() {
        if (saveDir == null) {
            String suite = appProperty("MIDlet-Name");
            if (suite == null) {
                String jar = gameJar();
                suite = jar == null ? "app" : jar.substring(jar.lastIndexOf('/') + 1);
            }
            String vendor = appProperty("MIDlet-Vendor");
            String id = safeName(vendor == null ? suite : vendor + "_" + suite);
            String root = sdRoot();
            saveDir = (root != null ? root : "/") + "saves/" + id + "/";
            boolean replay = "replay".equals(runArg());     // a test run: always the same (empty) save data
            if (replay) saveDir = (root != null ? root : "/") + "j2me/replay/";
            mkdirs(saveDir);
            String[] old = replay ? new java.io.File(saveDir).list() : null;
            for (int i = 0; old != null && i < old.length; i++) new java.io.File(saveDir + old[i]).delete();
        }
        return saveDir;
    }

    /** mkdir every missing level of a path like "1:/saves/x/" (FatFs drive prefix aware). */
    public static void mkdirs(String path) {
        int i = path.indexOf(":/") >= 0 ? path.indexOf(":/") + 2 : (path.startsWith("/") ? 1 : 0);
        while (i < path.length()) {
            int j = path.indexOf('/', i);
            if (j < 0) j = path.length();
            java.io.File f = new java.io.File(path.substring(0, j));
            if (!f.exists()) f.mkdir();
            i = j + 1;
        }
    }

    private Sys() {}
}
