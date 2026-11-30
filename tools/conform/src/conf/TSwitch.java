package conf;

public class TSwitch implements Conform.Test {
    static int ts(int k) { switch (k) { case -3: return 1; case -2: return 2; case -1: return 3; case 0: return 4; case 1: case 2: return 5; case 4: return 6; default: return 0; } }
    static int lk(int k) { switch (k) { case Integer.MIN_VALUE: return 1; case -1000000: return 2; case 0: return 3; case 7: return 4; case 100000: return 5; case Integer.MAX_VALUE: return 6; default: return 9; } }
    static int ft(int k) { int r = 0; switch (k) { case 0: r += 1; case 1: r += 10; case 2: r += 100; break; default: r = -1; case 5: r += 1000; } return r; }
    static int one(int k) { switch (k) { case 5: return 1; } return 2; } static int none(int k) { switch (k) { default: return 3; } }
    static int ch(char c) { switch (c) { case 'a': return 1; case 'z': return 26; case '￿': return 99; case ' ': return 0; default: return -c; } }
    static int by(byte b) { switch (b) { case -128: return 1; case 127: return 2; case 0: return 3; default: return 4; } }
    static int edge(int k) { switch (k) { case Integer.MAX_VALUE - 1: return 1; case Integer.MAX_VALUE: return 2; default: return 3; } } static int edge2(int k) { switch (k) { case Integer.MIN_VALUE: return 1; case Integer.MIN_VALUE + 1: return 2; default: return 3; } }
    static int str(String s) { switch (s) { case "one": return 1; case "two": return 2; case "Aa": return 3; case "BB": return 4; default: return 0; } }
    static int big(int k) { switch (k) { case 10: return 1; case 11: return 2; case 12: return 3; case 13: return 4; case 14: return 5; case 15: return 6; case 16: return 7; case 17: return 8; case 18: return 9; case 19: return 10; case 20: return 11; case 25: return 12; default: return k * 100; } }
    static int sm(int steps) { int st = 0, n = 0; for (int i = 0; i < steps; i++) switch (st) { case 0: st = 2; n += 1; break; case 1: st = 3; n *= 3; break; case 2: st = 1; n += 5; break; case 3: st = (n & 1) == 0 ? 0 : 2; n ^= i; break; } return n; }

    public void run() {
        for (int k = -6; k < 8; k++) { Conform.put(ts(k)); Conform.put(ft(k)); Conform.put(one(k)); Conform.put(none(k)); } Conform.hash("switch.table");
        for (int i = 0; i < TInt.V.length; i++) { Conform.put(lk(TInt.V[i])); Conform.put(ts(TInt.V[i])); Conform.put(ch((char) TInt.V[i])); Conform.put(by((byte) TInt.V[i])); Conform.put(edge(TInt.V[i])); Conform.put(edge2(TInt.V[i])); } Conform.put(lk(-1000000)); Conform.put(lk(7)); Conform.put(lk(100000)); Conform.hash("switch.lookup");
        for (int k = 5; k < 30; k++) Conform.put(big(k)); Conform.hash("switch.big"); Conform.show("switch.char", ch('a') + "," + ch('z') + "," + ch('￿') + "," + ch('b')); Conform.show("switch.string", str("one") + "" + str("two") + str("Aa") + str("BB") + str("x") + str("")); Conform.show("switch.state", sm(1000)); Conform.show("switch.fall", ft(0) + "," + ft(1) + "," + ft(2) + "," + ft(3) + "," + ft(5));
    }
}
