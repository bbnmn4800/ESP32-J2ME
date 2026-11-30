package java.util;

/* Gregorian calendar (CLDC 1.1 API). set() is lenient, as in the reference implementation. */
public class Calendar {
    public static final int ERA = 0, YEAR = 1, MONTH = 2, WEEK_OF_YEAR = 3, WEEK_OF_MONTH = 4,
        DATE = 5, DAY_OF_MONTH = 5, DAY_OF_YEAR = 6, DAY_OF_WEEK = 7, DAY_OF_WEEK_IN_MONTH = 8,
        AM_PM = 9, HOUR = 10, HOUR_OF_DAY = 11, MINUTE = 12, SECOND = 13, MILLISECOND = 14,
        ZONE_OFFSET = 15, DST_OFFSET = 16, FIELD_COUNT = 17;
    public static final int JANUARY = 0, FEBRUARY = 1, MARCH = 2, APRIL = 3, MAY = 4, JUNE = 5,
        JULY = 6, AUGUST = 7, SEPTEMBER = 8, OCTOBER = 9, NOVEMBER = 10, DECEMBER = 11;
    public static final int SUNDAY = 1, MONDAY = 2, TUESDAY = 3, WEDNESDAY = 4, THURSDAY = 5,
        FRIDAY = 6, SATURDAY = 7;
    public static final int AM = 0, PM = 1;

    protected long time;
    private TimeZone zone = TimeZone.getDefault();

    protected Calendar() {
        this.time = System.currentTimeMillis();
    }

    public static Calendar getInstance() {
        return new Calendar();
    }

    public static Calendar getInstance(TimeZone zone) {
        Calendar c = new Calendar();
        c.setTimeZone(zone);
        return c;
    }

    public final void setTime(Date date) {
        this.time = date.getTime();
    }

    public final Date getTime() {
        return new Date(time);
    }

    public void setTimeInMillis(long millis) {
        this.time = millis;
    }

    public long getTimeInMillis() {
        return time;
    }

    public void setTimeZone(TimeZone value) {
        if(value == null)
            throw new NullPointerException();
        zone = value;
    }

    public TimeZone getTimeZone() {
        return zone;
    }

    public boolean equals(Object obj) {
        return (obj instanceof Calendar) && ((Calendar)obj).time == time;
    }

    public int hashCode() {
        return (int)(time ^ (time >>> 32));
    }

    public boolean before(Object when) {
        return (when instanceof Calendar) && time < ((Calendar)when).time;
    }

    public boolean after(Object when) {
        return (when instanceof Calendar) && time > ((Calendar)when).time;
    }

    private static long floorDiv(long a, long b) {
        long q = a / b;
        return (a % b < 0) ? q - 1 : q;
    }

    /* days since 1970-01-01 of a proleptic Gregorian date; month may be out of range */
    private static long daysFrom(long year, long month, long day) {
        year += floorDiv(month, 12);
        month -= floorDiv(month, 12) * 12;
        long y = (month < 2) ? year - 1 : year;
        long era = floorDiv(y, 400);
        long yoe = y - era * 400;
        long doy = (153 * ((month + 10) % 12) + 2) / 5;
        long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
        return era * 146097 + doe - 719468 + (day - 1);
    }

    public void set(int field, int value) {
        long local = time + zone.getRawOffset();
        long days = floorDiv(local, 86400000L);
        long ms = local - days * 86400000L;
        int[] f = fields(days);
        switch(field) {
            case YEAR:         days = daysFrom(value, f[1], f[2]); break;
            case MONTH:        days = daysFrom(f[0], value, f[2]); break;
            case DATE:         days = daysFrom(f[0], f[1], value); break;
            case DAY_OF_YEAR:  days = daysFrom(f[0], 0, value); break;
            case DAY_OF_WEEK:  days += value - dayOfWeek(days); break;
            case AM_PM:        ms = ms % 43200000L + value * 43200000L; break;
            case HOUR:         ms = (ms / 43200000L) * 43200000L + value * 3600000L + ms % 3600000L; break;
            case HOUR_OF_DAY:  ms = value * 3600000L + ms % 3600000L; break;
            case MINUTE:       ms = ms - (ms / 60000L % 60) * 60000L + value * 60000L; break;
            case SECOND:       ms = ms - (ms / 1000L % 60) * 1000L + value * 1000L; break;
            case MILLISECOND:  ms = ms - ms % 1000L + value; break;
            default:           if(field < 0 || field >= FIELD_COUNT) throw new ArrayIndexOutOfBoundsException(field); return;
        }
        time = days * 86400000L + ms - zone.getRawOffset();
    }

    private static int dayOfWeek(long days) {
        long d = (days + 4) % 7;
        return (int)(d < 0 ? d + 7 : d) + 1;
    }

    /* { year, month 0-11, day of month } */
    private static int[] fields(long days) {
        long z = days + 719468;
        long era = floorDiv(z, 146097);
        long doe = z - era * 146097;
        long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
        long doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
        long mp = (5 * doy + 2) / 153;
        int d = (int)(doy - (153 * mp + 2) / 5 + 1);
        int m = (int)(mp < 10 ? mp + 2 : mp - 10);
        return new int[] { (int)(yoe + era * 400) + (m < 2 ? 1 : 0), m, d };
    }

    public int get(int field) {
        long local = time + zone.getRawOffset();
        long days = floorDiv(local, 86400000L);
        int ms = (int)(local - days * 86400000L);
        switch(field) {
            case ERA:          return 1;
            case YEAR:         return fields(days)[0];
            case MONTH:        return fields(days)[1];
            case DATE:         return fields(days)[2];
            case DAY_OF_YEAR:  return (int)(days - daysFrom(fields(days)[0], 0, 1)) + 1;
            case DAY_OF_WEEK:  return dayOfWeek(days);
            case DAY_OF_WEEK_IN_MONTH: return (fields(days)[2] - 1) / 7 + 1;
            case WEEK_OF_MONTH: { int d = fields(days)[2]; return (d + dayOfWeek(days - d + 1) - 2) / 7 + 1; }
            case WEEK_OF_YEAR: { int d = get(DAY_OF_YEAR); return (d + dayOfWeek(days - d + 1) - 2) / 7 + 1; }
            case HOUR_OF_DAY:  return ms / 3600000;
            case HOUR:         return (ms / 3600000) % 12;
            case AM_PM:        return (ms < 43200000) ? AM : PM;
            case MINUTE:       return (ms / 60000) % 60;
            case SECOND:       return (ms / 1000) % 60;
            case MILLISECOND:  return ms % 1000;
            case ZONE_OFFSET:  return zone.getRawOffset();
            case DST_OFFSET:   return 0;
            default:           throw new ArrayIndexOutOfBoundsException(field);
        }
    }
}
