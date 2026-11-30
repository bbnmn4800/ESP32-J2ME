package conf;

/** Division and remainder by constants (compiled without a divide instruction). */
public class TDiv implements Conform.Test {
    static int op(int which, int x) {
        switch (which) {
            case 0: return x / 2 * 31 + x % 2;
            case 1: return x / 3 * 31 + x % 3;
            case 2: return x / 4 * 31 + x % 4;
            case 3: return x / 5 * 31 + x % 5;
            case 4: return x / 6 * 31 + x % 6;
            case 5: return x / 7 * 31 + x % 7;
            case 6: return x / 8 * 31 + x % 8;
            case 7: return x / 9 * 31 + x % 9;
            case 8: return x / 10 * 31 + x % 10;
            case 9: return x / 11 * 31 + x % 11;
            case 10: return x / 12 * 31 + x % 12;
            case 11: return x / 13 * 31 + x % 13;
            case 12: return x / 14 * 31 + x % 14;
            case 13: return x / 15 * 31 + x % 15;
            case 14: return x / 16 * 31 + x % 16;
            case 15: return x / 17 * 31 + x % 17;
            case 16: return x / 25 * 31 + x % 25;
            case 17: return x / 31 * 31 + x % 31;
            case 18: return x / 32 * 31 + x % 32;
            case 19: return x / 60 * 31 + x % 60;
            case 20: return x / 64 * 31 + x % 64;
            case 21: return x / 100 * 31 + x % 100;
            case 22: return x / 127 * 31 + x % 127;
            case 23: return x / 128 * 31 + x % 128;
            case 24: return x / 255 * 31 + x % 255;
            case 25: return x / 256 * 31 + x % 256;
            case 26: return x / 641 * 31 + x % 641;
            case 27: return x / 1000 * 31 + x % 1000;
            case 28: return x / 1023 * 31 + x % 1023;
            case 29: return x / 1024 * 31 + x % 1024;
            case 30: return x / 2048 * 31 + x % 2048;
            case 31: return x / 4096 * 31 + x % 4096;
            case 32: return x / 10000 * 31 + x % 10000;
            case 33: return x / 32767 * 31 + x % 32767;
            case 34: return x / 65535 * 31 + x % 65535;
            case 35: return x / 65536 * 31 + x % 65536;
            case 36: return x / 1000000 * 31 + x % 1000000;
            case 37: return x / 1073741824 * 31 + x % 1073741824;
            case 38: return x / 2147483647 * 31 + x % 2147483647;
            case 39: return x / Integer.MIN_VALUE * 31 + x % Integer.MIN_VALUE;
            case 40: return x / -1 * 31 + x % -1;
            case 41: return x / -2 * 31 + x % -2;
            case 42: return x / -3 * 31 + x % -3;
            case 43: return x / -4 * 31 + x % -4;
            case 44: return x / -5 * 31 + x % -5;
            case 45: return x / -7 * 31 + x % -7;
            case 46: return x / -10 * 31 + x % -10;
            case 47: return x / -100 * 31 + x % -100;
            case 48: return x / -1024 * 31 + x % -1024;
            case 49: return x / -65536 * 31 + x % -65536;
            case 50: return x / -1000003 * 31 + x % -1000003;
            case 51: return x / 1 * 31 + x % 1;
            default: return 0;
        }
    }

    public void run() {
        java.util.Random r = new java.util.Random(99);
        int[] x = new int[300];
        for (int i = 0; i < x.length; i++) x[i] = i < TInt.V.length ? TInt.V[i] : i < 150 ? r.nextInt() : r.nextInt() >> (r.nextInt() & 31);
        for (int k = 0; k < 52; k++) {
            for (int i = 0; i < x.length; i++) Conform.put(op(k, x[i]));
            for (int i = -300; i < 300; i++) Conform.put(op(k, i));
            Conform.hash("div.const" + k);
        }
    }
}
