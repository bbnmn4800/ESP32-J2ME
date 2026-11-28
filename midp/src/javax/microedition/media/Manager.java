package javax.microedition.media;

import java.io.InputStream;
import javax.microedition.media.control.VolumeControl;

/* Players for MIDI (audio/midi, audio/mid, audio/x-midi...) and WAV (PCM / IMA-ADPCM) are played
 * by the native engine (board.Audio -> espjvm/audio/j2me_audio.c); the format is detected from
 * the data itself, not the declared type. Anything else (AMR, MP3, tone sequences...) gets a
 * silent NullPlayer so the game's sound code still runs. */
public class Manager {
    public static final String TONE_DEVICE_LOCATOR = "device://tone";
    public static final String MIDI_DEVICE_LOCATOR = "device://midi";

    private static final String[] TYPES = { "audio/midi", "audio/mid", "audio/x-midi", "audio/sp-midi",
                                            "audio/x-wav", "audio/wav", "audio/x-tone-seq" };

    public static Player createPlayer(InputStream stream, String type) throws MediaException {
        if (stream == null) throw new IllegalArgumentException("stream is null");
        byte[] data;
        try { data = readAll(stream); }
        catch (java.io.IOException e) { throw new MediaException("read failed: " + e); }
        int h = -1;
        try { h = board.Audio.load(data, 0, data.length); } catch (Throwable t) {}
        System.out.println("[media] createPlayer " + type + " " + data.length + "B -> " + (h > 0 ? "native #" + h : "silent"));
        if (h > 0) return new NativePlayer(h, type);
        return new NullPlayer();
    }

    public static Player createPlayer(String locator) throws MediaException {
        if (locator == null) throw new IllegalArgumentException("locator is null");
        System.out.println("[media] createPlayer " + locator + " (silent)");
        return new NullPlayer();
    }

    public static void playTone(int note, int duration, int volume) throws MediaException {
        if (note < 0 || note > 127 || duration <= 0) throw new IllegalArgumentException("bad tone");
        try { board.Audio.tone(note, duration, volume); } catch (Throwable t) {}
    }

    public static String[] getSupportedContentTypes(String protocol) {
        String[] r = new String[TYPES.length];
        System.arraycopy(TYPES, 0, r, 0, r.length);
        return r;
    }

    public static String[] getSupportedProtocols(String contentType) { return new String[0]; }

    private static byte[] readAll(InputStream in) throws java.io.IOException {
        int avail = 0;
        try { avail = in.available(); } catch (java.io.IOException e) {}
        byte[] buf = new byte[avail > 0 ? avail : 4096];
        int n = 0;
        while (true) {
            if (n == buf.length) {
                byte[] nb = new byte[buf.length * 2];
                System.arraycopy(buf, 0, nb, 0, n);
                buf = nb;
            }
            int r = in.read(buf, n, buf.length - n);
            if (r < 0) break;
            n += r;
        }
        if (n == buf.length) return buf;
        byte[] out = new byte[n];
        System.arraycopy(buf, 0, out, 0, n);
        return out;
    }
}

/* Silent Player + VolumeControl. Fires STARTED then END_OF_MEDIA on start() so games that
 * block waiting for a one-shot sound to finish (e.g. intro/splash) proceed immediately. */
class NullPlayer implements Player {
    private int state = UNREALIZED;
    private int loopCount = 1;
    private final VolumeControl vol = new NullVolume();
    private final java.util.Vector<PlayerListener> listeners = new java.util.Vector<>();

    public void realize()  { state = REALIZED; }
    public void prefetch() { state = PREFETCHED; }
    public void start() {
        /* Stay in STARTED so games that poll getState()==STARTED proceed. (Earlier we
         * immediately went PREFETCHED + fired END_OF_MEDIA, which can wedge such polls.) */
        state = STARTED;
        fire(PlayerListener.STARTED, Long.valueOf(0));
    }
    public void stop()     { state = PREFETCHED; }
    public void deallocate() { state = REALIZED; }
    public void close()    { state = CLOSED; }
    public void setLoopCount(int count) { loopCount = count; }
    public long setMediaTime(long now) { return now; }
    public long getMediaTime() { return 0; }
    public int  getState() { return state; }
    public long getDuration() { return TIME_UNKNOWN; }
    public String getContentType() { return null; }
    public void addPlayerListener(PlayerListener l) { if (l != null) listeners.addElement(l); }
    public void removePlayerListener(PlayerListener l) { listeners.removeElement(l); }
    public Control getControl(String controlType) { return vol; }
    public Control[] getControls() { return new Control[] { vol }; }

    private void fire(String event, Object data) {
        for (int i = 0; i < listeners.size(); i++) {
            try { listeners.elementAt(i).playerUpdate(this, event, data); } catch (Throwable t) {}
        }
    }
}

class NullVolume implements VolumeControl {
    private int level = 100; private boolean muted;
    public int setLevel(int l) { level = l; return level; }
    public int getLevel() { return level; }
    public void setMute(boolean m) { muted = m; }
    public boolean isMuted() { return muted; }
}
