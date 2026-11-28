package javax.microedition.media;

import java.util.Vector;
import javax.microedition.media.control.VolumeControl;

/* A Player backed by the native sound engine (board.Audio). MIDP state machine
 * UNREALIZED -> REALIZED -> PREFETCHED <-> STARTED, CLOSED; events STARTED / STOPPED /
 * END_OF_MEDIA / VOLUME_CHANGED / CLOSED go to the listeners.
 *
 * END_OF_MEDIA is detected by polling native status: from board.Audio.pump() (called every
 * frame by the display, on the game thread) and from getState()/getMediaTime(). Listeners are
 * never called while holding a lock of ours — the game's listener typically synchronizes on its
 * own sound object, whose thread may at the same moment be calling into this player. */
final class NativePlayer implements Player, VolumeControl {
    private static final Object LOCK = new Object();
    private static final Vector<NativePlayer> live = new Vector<>();
    private static int lastSerial = -1;
    private static boolean hooked;

    private final int h;
    private final String type;
    private volatile int state = UNREALIZED;
    private int seenEom;
    private int loopCount = 1;
    private int level = 100;
    private boolean muted;
    private final Vector<PlayerListener> listeners = new Vector<>();

    NativePlayer(int handle, String contentType) {
        h = handle;
        type = contentType;
        seenEom = board.Audio.status(h) >>> 1;
        synchronized (LOCK) {
            live.addElement(this);
            if (!hooked) {
                hooked = true;
                board.Audio.setPumpHook(new Runnable() {
                    public void run() { pumpAll(); }
                });
            }
        }
    }

    /* ---- event polling ---- */
    static void pumpAll() {
        int s = board.Audio.serial();
        if (s == lastSerial) return;
        lastSerial = s;
        Object[] snap;
        synchronized (LOCK) {
            snap = new Object[live.size()];
            live.copyInto(snap);
        }
        for (int i = 0; i < snap.length; i++) ((NativePlayer) snap[i]).sync();
    }

    private void sync() {
        if (state == CLOSED) return;
        int eom = board.Audio.status(h) >>> 1;
        boolean fire = false;
        synchronized (LOCK) {
            if (eom != seenEom) {
                seenEom = eom;
                if (state == STARTED) state = PREFETCHED;
                fire = true;
            }
        }
        if (fire) fire(PlayerListener.END_OF_MEDIA, Long.valueOf(board.Audio.getTime(h)));
    }

    private void fire(String event, Object data) {
        Object[] ls;
        synchronized (listeners) {
            if (listeners.isEmpty()) return;
            ls = new Object[listeners.size()];
            listeners.copyInto(ls);
        }
        for (int i = 0; i < ls.length; i++) {
            try { ((PlayerListener) ls[i]).playerUpdate(this, event, data); } catch (Throwable t) {}
        }
    }

    private void checkOpen() {
        if (state == CLOSED) throw new IllegalStateException("Player is closed");
    }

    /* ---- Player ---- */
    public void realize() throws MediaException {
        checkOpen();
        if (state == UNREALIZED) state = REALIZED;
    }

    public void prefetch() throws MediaException {
        checkOpen();
        if (state == UNREALIZED || state == REALIZED) state = PREFETCHED;
    }

    public void start() throws MediaException {
        checkOpen();
        if (state == STARTED) return;
        /* An end-of-media we have not delivered yet is stale now that the game restarts the
         * player: absorb it instead of firing it into the new run. */
        synchronized (LOCK) { seenEom = board.Audio.status(h) >>> 1; }
        state = STARTED;
        board.Audio.start(h);
        fire(PlayerListener.STARTED, Long.valueOf(board.Audio.getTime(h)));
    }

    public void stop() throws MediaException {
        checkOpen();
        if (state != STARTED) return;
        board.Audio.stop(h);
        state = PREFETCHED;
        fire(PlayerListener.STOPPED, Long.valueOf(board.Audio.getTime(h)));
    }

    public void deallocate() {
        checkOpen();
        if (state == STARTED) {
            try { stop(); } catch (MediaException e) {}
        }
        if (state == PREFETCHED) state = REALIZED;
    }

    public void close() {
        if (state == CLOSED) return;
        board.Audio.close(h);
        state = CLOSED;
        synchronized (LOCK) { live.removeElement(this); }
        fire(PlayerListener.CLOSED, null);
        listeners.removeAllElements();
    }

    public void setLoopCount(int count) {
        checkOpen();
        if (count == 0) throw new IllegalArgumentException("loop count 0");
        loopCount = count;
        board.Audio.setLoops(h, count);
    }

    public long setMediaTime(long now) throws MediaException {
        checkOpen();
        if (state == UNREALIZED) throw new IllegalStateException("unrealized");
        return board.Audio.setTime(h, now < 0 ? 0 : now);
    }

    public long getMediaTime() {
        checkOpen();
        sync();
        return board.Audio.getTime(h);
    }

    public int getState() {
        if (state == STARTED) sync();
        return state;
    }

    public long getDuration() {
        checkOpen();
        return board.Audio.duration(h);
    }

    public String getContentType() {
        checkOpen();
        return type;
    }

    public void addPlayerListener(PlayerListener l) {
        checkOpen();
        if (l != null) listeners.addElement(l);
    }

    public void removePlayerListener(PlayerListener l) {
        checkOpen();
        listeners.removeElement(l);
    }

    /* ---- Controllable: this player is its own VolumeControl ---- */
    public Control getControl(String controlType) {
        checkOpen();
        if (controlType == null) throw new IllegalArgumentException();
        if (controlType.equals("VolumeControl") || controlType.equals("javax.microedition.media.control.VolumeControl"))
            return this;
        return null;
    }

    public Control[] getControls() {
        checkOpen();
        return new Control[] { this };
    }

    /* ---- VolumeControl ---- */
    public int setLevel(int l) {
        if (l < 0) l = 0; else if (l > 100) l = 100;
        boolean changed = l != level;
        level = l;
        if (!muted) board.Audio.setVolume(h, level);
        if (changed) fire(PlayerListener.VOLUME_CHANGED, this);
        return level;
    }

    public int getLevel() { return level; }

    public void setMute(boolean m) {
        if (m == muted) return;
        muted = m;
        board.Audio.setVolume(h, muted ? 0 : level);
        fire(PlayerListener.VOLUME_CHANGED, this);
    }

    public boolean isMuted() { return muted; }
}
