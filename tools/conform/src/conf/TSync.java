package conf;

public class TSync implements Conform.Test {
    int n; static int sn; final Object lock = new Object(); boolean turn; StringBuffer out = new StringBuffer();
    synchronized void inc() { n++; } static synchronized void sinc() { sn++; }
    void binc() { synchronized (this) { n++; } } static void cinc() { synchronized (TSync.class) { sn++; } }
    synchronized int re(int k) { return k == 0 ? n : re(k - 1) + 1; }
    static void join(Thread t) { try { t.join(20000); } catch (InterruptedException e) { } if (t.isAlive()) Conform.show("sync.STUCK", t.getName()); }
    static synchronized String classWait() { try { TSync.class.wait(20); return "ok"; } catch (IllegalMonitorStateException e) { return "imse"; } catch (InterruptedException e) { return "int"; } }
    static synchronized String classNotify() { try { TSync.class.notifyAll(); return "ok"; } catch (IllegalMonitorStateException e) { return "imse"; } }
    synchronized String selfWait() { try { wait(20); return "ok"; } catch (IllegalMonitorStateException e) { return "imse"; } catch (InterruptedException e) { return "int"; } }

    class Pong extends Thread { final boolean me; Pong(boolean m) { me = m; } public void run() { for (int i = 0; i < 100; i++) synchronized (lock) { while (turn != me) try { lock.wait(); } catch (InterruptedException e) { } out.append(me ? 'a' : 'b'); turn = !me; lock.notifyAll(); } } }
    static class Buf { int[] q = new int[4]; int h, t, c; synchronized void put(int v) throws InterruptedException { while (c == q.length) wait(); q[t] = v; t = (t + 1) % q.length; c++; notifyAll(); } synchronized int get() throws InterruptedException { while (c == 0) wait(); int v = q[h]; h = (h + 1) % q.length; c--; notifyAll(); return v; } }

    public void run() {
        Thread[] t = new Thread[4];
        for (int i = 0; i < 4; i++) { final int k = i; t[i] = new Thread() { public void run() { for (int j = 0; j < 3000; j++) { if ((k & 1) == 0) inc(); else binc(); } } }; } for (int i = 0; i < 4; i++) t[i].start(); for (int i = 0; i < 4; i++) join(t[i]); Conform.show("sync.counter", n);
        for (int i = 0; i < 4; i++) { final int k = i; t[i] = new Thread() { public void run() { for (int j = 0; j < 1500; j++) { if ((k & 1) == 0) sinc(); else cinc(); } } }; } for (int i = 0; i < 4; i++) t[i].start(); for (int i = 0; i < 4; i++) join(t[i]); Conform.show("sync.static", sn);
        Conform.show("sync.reentrant", re(20)); Thread a = new Pong(true), b = new Pong(false); turn = true; a.start(); b.start(); join(a); join(b); Conform.show("sync.pingpong", out.length() + "," + out.toString().substring(0, 8) + "," + out.toString().hashCode());
        final Buf buf = new Buf(); final long[] sum = new long[1]; Thread pr = new Thread() { public void run() { try { for (int i = 0; i < 800; i++) buf.put(i * 3); buf.put(-1); } catch (InterruptedException e) { } } }; Thread co = new Thread() { public void run() { try { int v; while ((v = buf.get()) >= 0) sum[0] = sum[0] * 7 + v; } catch (InterruptedException e) { } } }; pr.start(); co.start(); join(pr); join(co); Conform.show("sync.prodcons", sum[0]);
        String r = ""; try { lock.notify(); r += "ok"; } catch (IllegalMonitorStateException e) { r += "I"; } try { lock.wait(10); r += "ok"; } catch (IllegalMonitorStateException e) { r += "I"; } catch (InterruptedException e) { } synchronized (lock) { lock.notify(); lock.notifyAll(); r += "ok"; } Conform.show("sync.imse", r);
        Conform.show("sync.classmon", classWait() + classNotify() + selfWait()); long t0 = System.currentTimeMillis(); synchronized (lock) { try { lock.wait(120); } catch (InterruptedException e) { } } long dt = System.currentTimeMillis() - t0; Conform.show("sync.timeout", "" + (dt >= 110 && dt < 400));
        final String[] st = { "none" }; Thread w = new Thread() { public void run() { synchronized (lock) { try { lock.wait(5000); st[0] = "woke"; } catch (InterruptedException e) { st[0] = "interrupted"; } } } }; w.start(); try { Thread.sleep(80); } catch (InterruptedException e) { } w.interrupt(); join(w); Conform.show("sync.interrupt", st[0]);
        w = new Thread() { public void run() { try { Thread.sleep(5000); st[0] = "slept"; } catch (InterruptedException e) { st[0] = "sleepint"; } } }; w.start(); try { Thread.sleep(80); } catch (InterruptedException e) { } w.interrupt(); join(w); Conform.show("sync.sleepint", st[0]);
        r = ""; Object nul = null; try { synchronized (nul) { r += "?"; } } catch (NullPointerException e) { r += "npe"; } synchronized (lock) { synchronized (lock) { synchronized (this) { r += "nested"; } } } int rv = early(); r += rv; final int[] freed = new int[1]; w = new Thread() { public void run() { synchronized (lock) { freed[0] = 1; } } }; w.start(); join(w); Conform.show("sync.block", r + freed[0]);
        final int[] got = new int[1]; Thread[] ws = new Thread[3]; for (int i = 0; i < 3; i++) { ws[i] = new Thread() { public void run() { synchronized (lock) { try { lock.wait(10000); } catch (InterruptedException e) { } got[0]++; } } }; ws[i].start(); } try { Thread.sleep(150); } catch (InterruptedException e) { } synchronized (lock) { lock.notify(); } try { Thread.sleep(150); } catch (InterruptedException e) { } int one; synchronized (lock) { one = got[0]; lock.notifyAll(); } for (int i = 0; i < 3; i++) join(ws[i]); Conform.show("sync.notifyone", one + "," + got[0]);
    }
    int early() { synchronized (lock) { for (int i = 0; i < 5; i++) if (i == 3) return i; } return -1; }
}
