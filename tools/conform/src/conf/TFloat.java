package conf;

public class TFloat implements Conform.Test {
    static final float[] F = { 0f, -0f, 1f, -1f, 0.1f, -0.1f, 1.5f, 2.5f, -2.5f, 3.4028235e38f, -3.4028235e38f, 1.4e-45f, 1.17549435e-38f, 1e10f, -1e10f, 2147483647f, -2147483648f,
        2147483904f, 9.2e18f, 9.3e18f, Float.POSITIVE_INFINITY, Float.NEGATIVE_INFINITY, Float.NaN, 123456.789f, 1e-10f };
    static final double[] D = { 0d, -0d, 1d, -1d, 0.1, -0.1, 1.5, 2.5, -2.5, 1.7976931348623157e308, 4.9e-324, 2.2250738585072014E-308, 1e10, -1e10, 2147483647.0, 2147483648.0,
        -2147483648.0, -2147483649.0, 9.2233720368547758E18, -9.2233720368547758E18, 1e19, Double.POSITIVE_INFINITY, Double.NEGATIVE_INFINITY, Double.NaN, 123456.789, 1e-10, Math.PI };
    float ff; double dd; static float sf; static double sd;

    static double many(float a, double b, int c, long d, float e, double f) { return a * b - c / (double) (d + 1) + e * f; }

    public void run() {
        for (int i = 0; i < F.length; i++) for (int j = 0; j < F.length; j++) { Conform.put(F[i] + F[j]); Conform.put(F[i] - F[j]); } Conform.hash("float.addsub");
        for (int i = 0; i < F.length; i++) for (int j = 0; j < F.length; j++) Conform.put(F[i] * F[j]); Conform.hash("float.mul");
        for (int i = 0; i < F.length; i++) for (int j = 0; j < F.length; j++) Conform.put(F[i] / F[j]); Conform.hash("float.div");
        for (int i = 0; i < F.length; i++) for (int j = 0; j < F.length; j++) Conform.put(F[i] % F[j]); Conform.hash("float.rem");
        for (int i = 0; i < F.length; i++) for (int j = 0; j < F.length; j++) { int k = 0; if (F[i] < F[j]) k |= 1; if (F[i] <= F[j]) k |= 2; if (F[i] > F[j]) k |= 4; if (F[i] >= F[j]) k |= 8; if (F[i] == F[j]) k |= 16; if (F[i] != F[j]) k |= 32; if (!(F[i] < F[j])) k |= 64; if (!(F[i] > F[j])) k |= 128; Conform.put(k); } Conform.hash("float.cmp");
        for (int i = 0; i < F.length; i++) Conform.put(-F[i]); Conform.hash("float.neg");
        for (int i = 0; i < F.length; i++) Conform.put((int) F[i]); Conform.hash("float.f2i");
        for (int i = 0; i < F.length; i++) Conform.put((long) F[i]); Conform.hash("float.f2l");
        for (int i = 0; i < F.length; i++) Conform.put((double) F[i]); Conform.hash("float.f2d");
        for (int i = 0; i < D.length; i++) for (int j = 0; j < D.length; j++) { Conform.put(D[i] + D[j]); Conform.put(D[i] - D[j]); } Conform.hash("double.addsub");
        for (int i = 0; i < D.length; i++) for (int j = 0; j < D.length; j++) Conform.put(D[i] * D[j]); Conform.hash("double.mul");
        for (int i = 0; i < D.length; i++) for (int j = 0; j < D.length; j++) Conform.put(D[i] / D[j]); Conform.hash("double.div");
        for (int i = 0; i < D.length; i++) for (int j = 0; j < D.length; j++) Conform.put(D[i] % D[j]); Conform.hash("double.rem");
        for (int i = 0; i < D.length; i++) for (int j = 0; j < D.length; j++) { int k = 0; if (D[i] < D[j]) k |= 1; if (D[i] <= D[j]) k |= 2; if (D[i] > D[j]) k |= 4; if (D[i] >= D[j]) k |= 8; if (D[i] == D[j]) k |= 16; if (D[i] != D[j]) k |= 32; if (!(D[i] < D[j])) k |= 64; if (!(D[i] > D[j])) k |= 128; Conform.put(k); } Conform.hash("double.cmp");
        for (int i = 0; i < D.length; i++) Conform.put(-D[i]); Conform.hash("double.neg");
        for (int i = 0; i < D.length; i++) Conform.put((int) D[i]); Conform.hash("double.d2i");
        for (int i = 0; i < D.length; i++) Conform.put((long) D[i]); Conform.hash("double.d2l");
        for (int i = 0; i < D.length; i++) Conform.put((float) D[i]); Conform.hash("double.d2f");
        for (int i = 0; i < D.length; i++) Conform.put(many((float) D[i], D[(i + 3) % D.length], i * 100000, i * 10000000000L, F[i % F.length], D[(i * 7) % D.length])); Conform.hash("double.many");
        for (int i = 0; i < TInt.V.length; i++) { Conform.put((float) TInt.V[i]); Conform.put((double) TInt.V[i]); } Conform.hash("float.i2f");
        for (int i = 0; i < TLong.V.length; i++) { Conform.put((float) TLong.V[i]); Conform.put((double) TLong.V[i]); } Conform.hash("float.l2f");
        for (int i = 0; i < 20; i++) { ff += 0.25f * i; dd -= ff / 3.0; sf = ff = ff * 1.01f; sd = dd = sd + dd; Conform.put(ff++); Conform.put(--dd); Conform.put(sf *= 2); Conform.put(sd /= 1.5); } Conform.hash("float.fields");
        float x = 0f, y = 1f, z = 2f; x += y; y *= z; z /= x; double p = 0.0, q = 1.0; p += q; q = p * z; Conform.put(x); Conform.put(y); Conform.put(z); Conform.put(p); Conform.put(q); Conform.hash("float.locals");
        double s = 0; for (int i = 0; i < 300; i++) s += Math.sqrt(i) ; Conform.put(s); Conform.hash("double.sqrt");
        for (int i = -10; i < 10; i++) { Conform.put(Math.floor(i * 0.37)); Conform.put(Math.ceil(i * 0.37)); Conform.put(Math.abs(i * 0.5)); Conform.put(Math.max(i * 0.5, -1.0)); Conform.put(Math.min(i * 0.5f, 2.0f)); } Conform.hash("double.math");
        Conform.show("float.bits", Integer.toHexString(Float.floatToIntBits(0f / 0f)) + "," + Float.intBitsToFloat(0x40490fdb) + "," + Long.toHexString(Double.doubleToLongBits(-0.0)));
        int lo = (int) (Math.sin(0.5) * 1000000), co = (int) (Math.cos(2.5) * 1000000), ta = (int) (Math.tan(1.1) * 1000000); Conform.show("double.trig", lo + "," + co + "," + ta + "," + (int) (Math.toRadians(90) * 100000) + "," + (int) Math.toDegrees(Math.PI));
    }
}
