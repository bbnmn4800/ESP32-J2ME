package conf;

public class TLong implements Conform.Test {
    static final long[] V = { 0, 1, -1, 2, -2, 7, -7, 63, 64, 65, 255, 65536, 0x7FFFFFFFL, 0x80000000L, 0xFFFFFFFFL, 0x100000000L, -0x80000000L, -0x80000001L,
        0x123456789ABCDEFL, 0xFEDCBA9876543210L, Long.MAX_VALUE, Long.MIN_VALUE, Long.MAX_VALUE - 1, Long.MIN_VALUE + 1, 1000000007L, -998244353L };

    static long fact(int n) { return n <= 1 ? 1L : n * fact(n - 1); }
    static long mix(int a, long b, int c, long d, short e, long f) { return a + b * c - d / (e == 0 ? 1 : e) + f; }
    long f1; static long s1; long f2 = 5;

    public void run() {
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) Conform.put(V[i] + V[j]); Conform.hash("long.add");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) Conform.put(V[i] - V[j]); Conform.hash("long.sub");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) Conform.put(V[i] * V[j]); Conform.hash("long.mul");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) try { Conform.put(V[i] / V[j]); } catch (ArithmeticException e) { Conform.put(97); } Conform.hash("long.div");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) try { Conform.put(V[i] % V[j]); } catch (ArithmeticException e) { Conform.put(96); } Conform.hash("long.rem");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { Conform.put(V[i] & V[j]); Conform.put(V[i] | V[j]); Conform.put(V[i] ^ V[j]); } Conform.hash("long.logic");
        for (int i = 0; i < V.length; i++) for (int j = -70; j < 140; j++) { Conform.put(V[i] << j); Conform.put(V[i] >> j); Conform.put(V[i] >>> j); } Conform.hash("long.shift");
        for (int i = 0; i < V.length; i++) for (int j = 0; j < V.length; j++) { int k = 0; if (V[i] < V[j]) k |= 1; if (V[i] <= V[j]) k |= 2; if (V[i] > V[j]) k |= 4; if (V[i] >= V[j]) k |= 8; if (V[i] == V[j]) k |= 16; if (V[i] != V[j]) k |= 32; Conform.put(k); } Conform.hash("long.cmp");
        for (int i = 0; i < V.length; i++) { Conform.put(-V[i]); Conform.put(~V[i]); Conform.put((int) V[i]); Conform.put((long) (int) V[i]); } Conform.hash("long.neg");
        Conform.show("long.fact", fact(20));
        Conform.show("long.mix", mix(3, 4000000000L, -7, 99999999999L, (short) -3, Long.MIN_VALUE));
        for (int i = 0; i < 20; i++) { f1 += i; s1 -= f1 * i; f2 = f1 = s1 ^ f2; this.f1++; s1--; Conform.put(f1++); Conform.put(++s1); Conform.put(f2 += 3); } Conform.hash("long.fields");
        long l0 = 1, l1 = 2, l2 = 3, l3 = 4; l0 += l1; l1 *= l2; l2 -= l3; l3 <<= l0; long tmp = l0; l0 = l3; l3 = tmp; Conform.put(l0); Conform.put(l1); Conform.put(l2); Conform.put(l3); Conform.hash("long.locals");
        Conform.show("long.str", Long.toString(Long.MIN_VALUE) + Long.MAX_VALUE + 0L + -1L);
    }
}
