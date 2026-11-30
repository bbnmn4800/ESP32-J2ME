package conf;

public class TConv implements Conform.Test {
    byte bf; short sf; char cf; boolean zf; static byte bs; static short ss; static char cs; static boolean zs;
    static byte rb(int v) { return (byte) v; } static short rs(int v) { return (short) v; } static char rc(int v) { return (char) v; } static boolean rz(int v) { return v > 5; }

    public void run() {
        for (int i = 0; i < TInt.V.length; i++) { int v = TInt.V[i]; Conform.put((byte) v); Conform.put((short) v); Conform.put((char) v); Conform.put((int) (byte) v); Conform.put((long) (char) v); Conform.put((char) (byte) v); Conform.put((short) (char) v); Conform.put((byte) (char) v); } Conform.hash("conv.narrow");
        for (int i = 0; i < TInt.V.length; i++) { int v = TInt.V[i]; bf = (byte) v; sf = (short) v; cf = (char) v; zf = v > 0; Conform.put(bf); Conform.put(sf); Conform.put((int) cf); Conform.put(zf); bf += 100; sf *= 3; cf++; bf >>= 1; cf >>= 1; sf >>>= 1; Conform.put(bf); Conform.put(sf); Conform.put((int) cf); } Conform.hash("conv.fields");
        for (int i = 0; i < TInt.V.length; i++) { int v = TInt.V[i]; bs = (byte) v; ss = (short) v; cs = (char) v; zs = v < 0; Conform.put(bs); Conform.put(ss); Conform.put((int) cs); Conform.put(zs); bs--; ss -= 9; cs += 65535; Conform.put(bs); Conform.put(ss); Conform.put((int) cs); } Conform.hash("conv.statics");
        for (int i = 0; i < TInt.V.length; i++) { int v = TInt.V[i]; Conform.put(rb(v)); Conform.put(rs(v)); Conform.put((int) rc(v)); Conform.put(rz(v)); } Conform.hash("conv.returns");
        byte b = (byte) 200; short s = (short) 40000; char c = (char) -1; Conform.show("conv.locals", b + "," + s + "," + (int) c + "," + (b + s + c) + "," + (b & 0xFF) + "," + (s & 0xFFFF) + "," + (c >> 4) + "," + (b >> 2) + "," + (b >>> 28));
        char d = 'a'; d += 1; d++; Conform.show("conv.char", "" + d + (char) (d + 1) + (d + 1) + (int) d);
        int big = 0; for (int i = 0; i < 70000; i += 777) { char k = (char) i; byte m = (byte) (i >> 3); short n = (short) (i * 5); big = big * 17 + k + m * n; } Conform.show("conv.mixed", big);
    }
}
