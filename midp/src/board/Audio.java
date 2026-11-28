package board;

/* Native bridge to the sound engine (espjvm/audio/j2me_audio.c, registered as
 * NATIVE_CLASS("board/Audio", ...)). MIDI (type 0/1) and PCM/IMA-ADPCM WAV are played by a
 * native mixer task; handles are small ints, <= 0 means the data was not playable.
 *
 * Player events (END_OF_MEDIA) are not pushed from native code: the display calls pump() on the
 * game's own thread every frame (same reasoning as touch input — a separate Java event thread
 * would compete with the game's flat-out render loop), and javax.microedition.media hooks in. */
public final class Audio {
    public static native int  load(byte[] data, int off, int len);
    public static native void start(int h);
    public static native void stop(int h);
    public static native void close(int h);
    public static native void setVolume(int h, int level);     // 0..100
    public static native void setLoops(int h, int count);      // -1 = forever
    public static native long getTime(int h);                  // microseconds
    public static native long setTime(int h, long us);
    public static native long duration(int h);                 // microseconds, -1 unknown
    /** bit0 = playing, bits 1.. = END_OF_MEDIA count. */
    public static native int  status(int h);
    /** Bumped whenever any player reaches its end. */
    public static native int  serial();
    public static native void tone(int note, int durationMs, int volume);

    private static Runnable pumpHook;

    public static void setPumpHook(Runnable r) { pumpHook = r; }

    /** Deliver pending media events on the calling thread. Cheap when nothing happened. */
    public static void pump() {
        Runnable r = pumpHook;
        if (r != null) r.run();
    }

    private Audio() {}
}
