package java.lang;

import java.util.Objects;
import java.lang.annotation.Native;
import jdk.internal.vm.annotation.ForceInline;

public final class String implements Comparable<String>, CharSequence {
    private final byte[] value;
    private final byte coder;
    private int hash;
    private boolean hashIsZero;

    @Native static final byte LATIN1 = 0;
    @Native static final byte UTF16  = 1;

    /* Implemented in flint_native_string.cpp. pack: chars as Latin-1 bytes when they all fit, else
     * UTF-16LE (the length tells which). Strings that fit are always Latin-1, so equal strings have
     * equal coders. */
    private static native byte[] pack(char[] value, int offset, int count);

    private static native String fromUtf8(byte[] bytes, int offset, int count);

    public String() {
        value = "".value;
        coder = "".coder;
    }

    public String(String original) {
        value = original.value;
        coder = original.coder;
    }

    public String(char[] value) {
        this(value, 0, value.length);
    }

    public String(char[] value, int offset, int count) {
        this.value = pack(value, offset, count);
        this.coder = (this.value.length == count) ? LATIN1 : UTF16;
    }

    String(byte[] value, byte coder) {
        this(value, 0, value.length, coder);
    }

    String(byte[] value, int offset, int count, byte coder) {
        if(offset == 0 && count == value.length)
            this.value = value;
        else {
            this.value = new byte[count];
            System.arraycopy(value, offset, this.value, 0, count);
        }
        this.coder = coder;
    }

    public String(byte[] utf8Value) {
        this(utf8Value, 0, utf8Value.length);
    }

    public String(byte[] utf8Value, int offset, int count) {
        this(fromUtf8(utf8Value, offset, count));
    }

    /* Charset-named byte decode. Diamond Rush decodes /lang.f as "ISO-8859-1";
     * Latin-1 maps each byte directly to a char 0..255, which is exactly our
     * LATIN1 representation. UTF-8 is also accepted; anything else falls back
     * to Latin-1. (We never throw UnsupportedEncodingException.) */
    public String(byte[] bytes, int offset, int length, String charsetName) {
        this(decodeBytes(bytes, offset, length, charsetName));
    }

    public String(byte[] bytes, String charsetName) {
        this(bytes, 0, bytes.length, charsetName);
    }

    /* Windows-1251 (Cyrillic) 0x80..0xFF -> Unicode; used by some Russian-localised J2ME games. */
    private static final String CP1251 = "\u0402\u0403\u201A\u0453\u201E\u2026\u2020\u2021\u20AC\u2030\u0409\u2039\u040A\u040C\u040B\u040F\u0452\u2018\u2019\u201C\u201D\u2022\u2013\u2014\uFFFD\u2122\u0459\u203A\u045A\u045C\u045B\u045F\u00A0\u040E\u045E\u0408\u00A4\u0490\u00A6\u00A7\u0401\u00A9\u0404\u00AB\u00AC\u00AD\u00AE\u0407\u00B0\u00B1\u0406\u0456\u0491\u00B5\u00B6\u00B7\u0451\u2116\u0454\u00BB\u0458\u0405\u0455\u0457\u0410\u0411\u0412\u0413\u0414\u0415\u0416\u0417\u0418\u0419\u041A\u041B\u041C\u041D\u041E\u041F\u0420\u0421\u0422\u0423\u0424\u0425\u0426\u0427\u0428\u0429\u042A\u042B\u042C\u042D\u042E\u042F\u0430\u0431\u0432\u0433\u0434\u0435\u0436\u0437\u0438\u0439\u043A\u043B\u043C\u043D\u043E\u043F\u0440\u0441\u0442\u0443\u0444\u0445\u0446\u0447\u0448\u0449\u044A\u044B\u044C\u044D\u044E\u044F";

    private static boolean isUtf8(String cs) { return cs.equalsIgnoreCase("UTF-8") || cs.equalsIgnoreCase("UTF8"); }
    private static boolean isCp1251(String cs) {
        return cs.equalsIgnoreCase("Cp1251") || cs.equalsIgnoreCase("windows-1251") || cs.equalsIgnoreCase("Windows1251");
    }
    private static boolean isLatin1(String cs) {
        return cs.equalsIgnoreCase("ISO-8859-1") || cs.equalsIgnoreCase("ISO8859_1") || cs.equalsIgnoreCase("ISO8859-1")
            || cs.equalsIgnoreCase("latin1") || cs.equalsIgnoreCase("US-ASCII") || cs.equalsIgnoreCase("ASCII");
    }

    private static String decodeBytes(byte[] bytes, int offset, int length, String charsetName) {
        if(charsetName == null) throw new NullPointerException();
        if(isUtf8(charsetName))
            return new String(bytes, offset, length);     // UTF-8 decode
        if(isCp1251(charsetName)) {
            char[] c = new char[length];
            for(int i = 0; i < length; i++) {
                int b = bytes[offset + i] & 0xFF;
                c[i] = b < 0x80 ? (char)b : CP1251.charAt(b - 0x80);
            }
            return new String(c);
        }
        return new String(bytes, offset, length, LATIN1);  // ISO-8859-1 / default
    }

    /** CLDC String.getBytes(String enc): UTF-8, ISO-8859-1 / US-ASCII, Cp1251. */
    public byte[] getBytes(String charsetName) throws java.io.UnsupportedEncodingException {
        if(charsetName == null) throw new NullPointerException();
        if(isUtf8(charsetName)) return getBytes();
        boolean cp = isCp1251(charsetName);
        if(!cp && !isLatin1(charsetName)) throw new java.io.UnsupportedEncodingException(charsetName);
        int len = length();
        byte[] r = new byte[len];
        for(int i = 0; i < len; i++) {
            char ch = charAt(i);
            int b = '?';
            if(ch < 0x80) b = ch;
            else if(cp) { int k = CP1251.indexOf(ch); if(k >= 0) b = 0x80 + k; }
            else if(ch <= 0xFF) b = ch;
            r[i] = (byte)b;
        }
        return r;
    }

    public String(StringBuffer buffer) {
        this(buffer.toString());
    }

    public String(StringBuilder builder) {
        this(builder.toString());
    }

    byte coder() {
        return coder;
    }

    byte[] value() {
        return value;
    }

    @Override
    public int length() {
        return value.length >>> coder;
    }

    @Override
    public native char charAt(int index);

    @Override
    public boolean isEmpty() {
        return value.length == 0;
    }

    public native boolean startsWith(String prefix, int toffset);

    public boolean startsWith(String prefix) {
        return startsWith(prefix, 0);
    }

    public boolean endsWith(String suffix) {
        return startsWith(suffix, length() - suffix.length());
    }

    public boolean contains(CharSequence s) {
        return indexOf(s.toString()) >= 0;
    }

    public int indexOf(int ch) {
        return indexOf(ch, 0);
    }

    public native int indexOf(int ch, int fromIndex);

    public int indexOf(String str) {
        return indexOf(str, 0);
    }

    public native int indexOf(String str, int fromIndex);

    public int lastIndexOf(int ch) {
        return lastIndexOf(ch, length() - 1);
    }

    public native int lastIndexOf(int ch, int fromIndex);

    public int lastIndexOf(String str) {
        return lastIndexOf(str, length());
    }

    public native int lastIndexOf(String str, int fromIndex);

    public native String concat(String str);

    public native String replace(char oldChar, char newChar);

    public String replace(CharSequence target, CharSequence replacement) {
        String targetStr = target.toString();
        int index = indexOf(targetStr);
        if(index >= 0) {
            int targetLength = target.length();
            StringBuilder sb = new StringBuilder();
            if(index != 0)
                sb = new StringBuilder(substring(0, index));
            sb.append(replacement);

            int startIndex = index + targetLength;
            index = indexOf(targetStr, index + targetLength);
            while(index >= 0) {
                if(index != startIndex)
                    sb.append(substring(startIndex, index));
                sb.append(replacement);
                startIndex = index + targetLength;
                index = indexOf(targetStr, startIndex);
            }
            if(startIndex < length())
                sb.append(substring(startIndex));
            return sb.toString();
        }
        return this;
    }

    public native void getChars(int srcBegin, int srcEnd, char[] dst, int dstBegin);

    void getBytes(byte[] dst, int dstBegin, byte coder) {
        if(this.coder == coder)
            System.arraycopy(value, 0, dst, dstBegin << coder, value.length);
        else {
            int len = value.length;
            if(dstBegin < 0 || ((dstBegin + len) << coder) > dst.length)
                throw new StringIndexOutOfBoundsException("Index out of bounds");
            dstBegin <<= coder;
            byte[] val = value;
            for(int i = 0; i < len; i++) {
                dst[dstBegin++] = val[i];
                dst[dstBegin++] = 0;
            }
        }
    }

    void getBytes(byte[] dst, int srcPos, int dstBegin, byte coder, int length) {
        if(this.coder == coder)
            System.arraycopy(value, srcPos << coder, dst, dstBegin << coder, length << coder);
        else {
            if(srcPos < 0 || srcPos >= length)
                throw new StringIndexOutOfBoundsException("Index " + srcPos + " out of bounds for length " + length);
            if((dstBegin < 0) || ((dstBegin + (length << coder)) > dst.length))
                throw new StringIndexOutOfBoundsException("Index out of bounds");
            dstBegin <<= coder;
            byte[] val = value;
            for(int i = 0; i < length; i++) {
                dst[dstBegin++] = val[i + srcPos];
                dst[dstBegin++] = 0;
            }
        }
    }

    public native byte[] getBytes();

    public String substring(int beginIndex) {
        return substring(beginIndex, length());
    }

    public native String substring(int beginIndex, int endIndex);

    @Override
    public CharSequence subSequence(int beginIndex, int endIndex) {
        return this.substring(beginIndex, endIndex);
    }

    public String[] split() {
        return coder == LATIN1 ? StringLatin1.split(value) : StringUTF16.split(value);
    }

    public String[] split(char ch) {
        String[] ret = coder == LATIN1 ? StringLatin1.split(value, ch) : StringUTF16.split(value, ch);
        if(ret == null)
            ret = new String[] {this};
        return ret;
    }

    public static String join(CharSequence delimiter, CharSequence... elements) {
        var delim = delimiter.toString();
        var elems = new String[elements.length];
        for(int i = 0; i < elements.length; i++)
            elems[i] = String.valueOf(elements[i]);
        return join("", "", delim, elems, elems.length);
    }

    public static String join(String prefix, String suffix, String delimiter, String[] elements, int size) {
        int icoder = prefix.coder() | suffix.coder();
        long len = (long)prefix.length() + suffix.length();
        if(size > 1) {
            len += (long)(size - 1) * delimiter.length();
            icoder |= delimiter.coder();
        }
        for(int i = 0; i < size; i++) {
            var el = elements[i];
            len += el.length();
            icoder |= el.coder();
        }
        byte coder = (byte)icoder;
        if(len < 0L || (len <<= coder) != (int)len)
            throw new OutOfMemoryError("Requested string length exceeds VM limit");
        byte[] value = new byte[(int)len];
        int off = 0;
        prefix.getBytes(value, off, coder);
        off += prefix.length();
        if(size > 0) {
            var el = elements[0];
            el.getBytes(value, off, coder);
            off += el.length();
            for(int i = 1; i < size; i++) {
                delimiter.getBytes(value, off, coder);
                off += delimiter.length();
                el = elements[i];
                el.getBytes(value, off, coder); off += el.length();
            }
        }
        suffix.getBytes(value, off, coder);
        return new String(value, 0, value.length, coder);
    }

    public static String join(CharSequence delimiter, Iterable<? extends CharSequence> elements) {
        Objects.requireNonNull(delimiter);
        Objects.requireNonNull(elements);
        var delim = delimiter.toString();
        var elems = new String[8];
        int size = 0;
        for(CharSequence cs: elements) {
            if(size >= elems.length) {
                String[] tmp = new String[elems.length << 1];
                System.arraycopy(elems, 0, tmp, 0, elems.length);
                elems = tmp;
            }
            elems[size++] = String.valueOf(cs);
        }
        return join("", "", delim, elems, size);
    }

    public native String toLowerCase();

    public native String toUpperCase();

    public native String trim();

    public String translateEscapes() {
        if(isEmpty())
            return "";
        char[] chars = toCharArray();
        int length = chars.length;
        int from = 0;
        int to = 0;
        while(from < length) {
            char ch = chars[from++];
            if(ch == '\\') {
                ch = from < length ? chars[from++] : '\0';
                switch(ch) {
                    case 'b':
                        ch = '\b';
                        break;
                    case 'f':
                        ch = '\f';
                        break;
                    case 'n':
                        ch = '\n';
                        break;
                    case 'r':
                        ch = '\r';
                        break;
                    case 's':
                        ch = ' ';
                        break;
                    case 't':
                        ch = '\t';
                        break;
                    case '\'':
                    case '\"':
                    case '\\':
                        break;
                    case '0': case '1': case '2': case '3':
                    case '4': case '5': case '6': case '7':
                        int limit = Integer.min(from + (ch <= '3' ? 2 : 1), length);
                        int code = ch - '0';
                        while(from < limit) {
                            ch = chars[from];
                            if(ch < '0' || '7' < ch)
                                break;
                            from++;
                            code = (code << 3) | (ch - '0');
                        }
                        ch = (char)code;
                        break;
                    case '\n':
                        continue;
                    case '\r':
                        if(from < length && chars[from] == '\n')
                            from++;
                        continue;
                    default: {
                        String msg = "Invalid escape sequence: " + ch + " " + Integer.toHexString((int)ch);
                        throw new IllegalArgumentException(msg);
                    }
                }
            }
            chars[to++] = ch;
        }
        return new String(chars, 0, to);
    }

    public native char[] toCharArray();

    public static String valueOf(Object obj) {
        return (obj == null) ? "null" : obj.toString();
    }

    public static String valueOf(char[] data) {
        return new String(data);
    }

    public static String valueOf(char[] data, int offset, int count) {
        return new String(data, offset, count);
    }

    public static String copyValueOf(char[] data, int offset, int count) {
        return new String(data, offset, count);
    }

    public static String copyValueOf(char[] data) {
        return new String(data);
    }


    public static String valueOf(boolean b) {
        return b ? "true" : "false";
    }

    public static native String valueOf(char c);

    public static String valueOf(int i) {
        return valueOf((long)i);
    }

    public static native String valueOf(long l);

    public static String valueOf(float f) {
        return Float.toString(f);
    }

    public static String valueOf(double d) {
        return Double.toString(d);
    }

    public native String intern();

    public String repeat(int count) {
        if(count < 0)
            throw new IllegalArgumentException("count is negative: " + count);
        if(count == 1)
            return this;
        byte[] value = this.value;
        int len = value.length;
        if(len == 0 || count == 0)
            return "";
        byte[] buff = new byte[len * count];
        for(int i = 0; i < count; i++)
            System.arraycopy(value, 0, buff, i * len, len);
        return new String(buff, 0, buff.length, this.coder);
    }

    @Override
    public String toString() {
        return this;
    }

    @Override
    public native boolean equals(Object anObject);

    public native boolean equalsIgnoreCase(String anotherString);

    @Override
    public native int compareTo(String anotherString);

    public native int compareToIgnoreCase(String str);

    public boolean regionMatches(int toffset, String other, int ooffset, int len) {
        return regionMatches(false, toffset, other, ooffset, len);
    }

    public native boolean regionMatches(boolean ignoreCase, int toffset, String other, int ooffset, int len);

    @Override
    public native int hashCode();
}
