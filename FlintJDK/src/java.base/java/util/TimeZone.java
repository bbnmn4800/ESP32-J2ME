package java.util;

/* Fixed-offset time zones: "GMT", "UTC" and "GMT+h[:mm]" / "GMT-h[:mm]". The default is GMT (the
 * boards have no time-zone setting). */
public class TimeZone {
    private final String id;
    private final int rawOffset;
    private static TimeZone def = new TimeZone("GMT", 0);

    public TimeZone() {
        this("GMT", 0);
    }

    private TimeZone(String id, int rawOffset) {
        this.id = id;
        this.rawOffset = rawOffset;
    }

    public int getOffset(int era, int year, int month, int day, int dayOfWeek, int millis) {
        return rawOffset;
    }

    public int getRawOffset() {
        return rawOffset;
    }

    public boolean useDaylightTime() {
        return false;
    }

    public String getID() {
        return id;
    }

    public static TimeZone getTimeZone(String id) {
        if(id == null)
            throw new NullPointerException();
        if((id.startsWith("GMT") || id.startsWith("UTC")) && id.length() > 4 && (id.charAt(3) == '+' || id.charAt(3) == '-')) {
            int h = 0, m = 0, n = 0;
            int i = 4;
            for(; i < id.length() && Character.isDigit(id.charAt(i)) && n < 2; i++, n++)
                h = h * 10 + (id.charAt(i) - '0');
            if(i < id.length() && id.charAt(i) == ':')
                i++;
            for(; i < id.length() && Character.isDigit(id.charAt(i)); i++)
                m = m * 10 + (id.charAt(i) - '0');
            if(i == id.length() && n > 0 && h < 24 && m < 60) {
                int off = (h * 60 + m) * 60000;
                return new TimeZone(id, id.charAt(3) == '-' ? -off : off);
            }
        }
        return new TimeZone(id.equals("UTC") ? "UTC" : "GMT", 0);
    }

    public static TimeZone getDefault() {
        return def;
    }

    public static String[] getAvailableIDs() {
        return new String[] { "GMT", "UTC" };
    }
}
