package conf;

import java.io.File;

/** Board only: lists the SD card (two levels). */
public class Ls {
    static void ls(String path, int depth) {
        File[] l = new File(path).listFiles();
        if (l == null) return;
        for (int i = 0; i < l.length; i++) {
            System.out.println("[ls] " + path + "/" + l[i].getName() + (l[i].isDirectory() ? "/" : " " + l[i].length()));
            if (l[i].isDirectory() && depth > 0) ls(path + "/" + l[i].getName(), depth - 1);
        }
    }
    public static void main(String[] a) { ls("1:", 1); System.out.println("[ls] end"); }
}
