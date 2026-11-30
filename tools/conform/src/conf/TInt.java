package conf;

public class TInt implements Conform.Test {
    static final int[] V = { 0, 1, -1, 2, -2, 7, -7, 31, 32, 33, 100, -100, 127, 128, -128, -129, 255, 256, 32767, 32768,
        -32768, -32769, 65535, 65536, 0x12345678, 0x89ABCDEF, Integer.MAX_VALUE, Integer.MIN_VALUE, Integer.MAX_VALUE - 1, Integer.MIN_VALUE + 1 };

    public void run() {
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] + V[j]); } Conform.hash("int.add");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] - V[j]); } Conform.hash("int.sub");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] * V[j]); } Conform.hash("int.mul");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { try { Conform.put(V[i] / V[j]); } catch (ArithmeticException e) { Conform.put(99); } } Conform.hash("int.div");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { try { Conform.put(V[i] % V[j]); } catch (ArithmeticException e) { Conform.put(98); } } Conform.hash("int.rem");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] & V[j]); Conform.put(V[i] | V[j]); Conform.put(V[i] ^ V[j]); } Conform.hash("int.logic");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] << V[j]); } Conform.hash("int.shl");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] >> V[j]); } Conform.hash("int.shr");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] >>> V[j]); } Conform.hash("int.ushr");
        for (int i = 0; i < V.length; i++) { Conform.put(-V[i]); Conform.put(~V[i]); } Conform.hash("int.neg");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) {
            int k = 0;
            if (V[i] < V[j]) k |= 1; if (V[i] <= V[j]) k |= 2; if (V[i] > V[j]) k |= 4; if (V[i] >= V[j]) k |= 8; if (V[i] == V[j]) k |= 16; if (V[i] != V[j]) k |= 32;
            if (V[i] < 0) k |= 64; if (V[i] <= 0) k |= 128; if (V[i] > 0) k |= 256; if (V[i] >= 0) k |= 512; if (V[i] == 0) k |= 1024; if (V[i] != 0) k |= 2048;
            Conform.put(k);
        } Conform.hash("int.cmp");
        int x = 5; x += 127; x -= 128; x++; x--; x += 1000; x -= 30000; x += -32768; Conform.show("int.iinc", x);
        int c = 0; c = 3; c += 32767; c *= -1; c /= 7; c %= 100; c <<= 3; c >>= 1; c >>>= 1; c &= 0xFFFF; c |= 0x10000; c ^= 0x55; Conform.show("int.compound", c);
        int con = 0; con += -1; con += 0; con += 1; con += 2; con += 3; con += 4; con += 5; con = con * 100 + (byte) -128; con = con * 1000 + (short) -32768; Conform.show("int.const", con);
        int count = 0; outer: for (int i = 0; i < 50; i++) { for (int j = 0; j < 50; j++) { if (j == i) continue outer; if (i * j > 900) break outer; count += i ^ j; } } Conform.show("int.loops", count);
        int w = 0, n = 0; do { w += n * n; n++; } while (n < 1000); while (n > 0) { w ^= n << 3; n -= 3; } Conform.show("int.dowhile", w);
        int t = 0; for (int i = -20; i < 20; i++) t = t * 3 + (i < 0 ? -i : i > 10 ? i * 2 : i == 5 ? 100 : 1); Conform.show("int.ternary", t);
        boolean b = false; for (int i = 0; i < 64; i++) { b ^= (i & 3) == 1 && (i & 4) != 0 || !((i & 8) == 0); Conform.put(b); } Conform.hash("int.bool");
    }
}
