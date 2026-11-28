package javax.microedition.media;

public interface PlayerListener {
    String STARTED = "started", STOPPED = "stopped", END_OF_MEDIA = "endOfMedia",
           VOLUME_CHANGED = "volumeChanged", DURATION_UPDATED = "durationUpdated",
           DEVICE_UNAVAILABLE = "deviceUnavailable", DEVICE_AVAILABLE = "deviceAvailable",
           CLOSED = "closed", ERROR = "error", BUFFERING_STARTED = "bufferingStarted",
           BUFFERING_STOPPED = "bufferingStopped", RECORD_STARTED = "recordStarted",
           RECORD_STOPPED = "recordStopped", RECORD_ERROR = "recordError";
    void playerUpdate(Player player, String event, Object eventData);
}
