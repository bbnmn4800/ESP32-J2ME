package java.lang;

import java.io.IOException;
import jdk.internal.math.DoubleToDecimal;
import jdk.internal.math.FloatToDecimal;

/* The character work is native (flint_native_string.cpp), which relies on the order of the first three
 * fields. coder: 0 = value holds Latin-1 bytes, 1 = UTF-16LE. */
abstract sealed class AbstractStringBuilder implements Appendable, CharSequence permits StringBuilder, StringBuffer {
    byte[] value;
    byte coder;
    int count;

    AbstractStringBuilder() {
        value = new byte[16];
    }

    AbstractStringBuilder(int capacity) {
        value = new byte[capacity];
    }

    AbstractStringBuilder(String str) {
        int len = str.length();
        coder = str.coder();
        value = new byte[(len + 16) << coder];
        append0(str, 0, len);
    }

    AbstractStringBuilder(CharSequence seq) {
        this(seq.toString());
    }

    private native void append0(String s, int start, int end);

    private native void append0(char c);

    private native void append0(char[] str, int offset, int len);

    private native void append0(long l);

    private native void insert0(int index, String s);

    private native void delete0(int start, int end);

    private native char charAt0(int index);

    private native void setCharAt0(int index, char ch);

    private native void reverse0();

    private native void setLength0(int newLength);

    private native void ensureCapacity0(int chars);

    private native String substring0(int start, int end);

    public void setCharAt(int index, char ch) {
        setCharAt0(index, ch);
    }

    public AbstractStringBuilder append(Object obj) {
        return append(String.valueOf(obj));
    }

    public AbstractStringBuilder append(String str) {
        if(str == null)
            str = "null";
        append0(str, 0, str.length());
        return this;
    }

    public AbstractStringBuilder append(StringBuffer sb) {
        return append(sb == null ? "null" : sb.toString());
    }

    @Override
    public AbstractStringBuilder append(CharSequence s) {
        return append(s == null ? "null" : s.toString());
    }

    @Override
    public AbstractStringBuilder append(CharSequence s, int start, int end) {
        append0(s == null ? "null" : s.toString(), start, end);
        return this;
    }

    public AbstractStringBuilder append(char[] str) {
        append0(str, 0, str.length);
        return this;
    }

    public AbstractStringBuilder append(char[] str, int offset, int len) {
        append0(str, offset, len);
        return this;
    }

    public AbstractStringBuilder append(boolean b) {
        append0(b ? "true" : "false", 0, b ? 4 : 5);
        return this;
    }

    @Override
    public AbstractStringBuilder append(char c) {
        append0(c);
        return this;
    }

    public AbstractStringBuilder append(int i) {
        append0((long)i);
        return this;
    }

    public AbstractStringBuilder append(long l) {
        append0(l);
        return this;
    }

    public AbstractStringBuilder append(float f) {
        try {
            FloatToDecimal.appendTo(f, this);
        }
        catch(IOException e) {
            throw new AssertionError(e);
        }
        return this;
    }

    public AbstractStringBuilder append(double d) {
        try {
            DoubleToDecimal.appendTo(d, this);
        }
        catch(IOException e) {
            throw new AssertionError(e);
        }
        return this;
    }

    int compareTo(AbstractStringBuilder another) {
        return (this == another) ? 0 : substring0(0, count).compareTo(another.substring0(0, another.count));
    }

    public void trimToSize() {
        int length = count << coder;
        if(length < value.length) {
            byte[] buff = new byte[length];
            System.arraycopy(value, 0, buff, 0, length);
            value = buff;
        }
    }

    public void setLength(int newLength) {
        setLength0(newLength);
    }

    @Override
    public int length() {
        return count;
    }

    @Override
    public char charAt(int index) {
        return charAt0(index);
    }

    public AbstractStringBuilder delete(int start, int end) {
        delete0(start, end);
        return this;
    }

    public AbstractStringBuilder deleteCharAt(int index) {
        if(index < 0 || index >= count)
            throw new StringIndexOutOfBoundsException("Index " + index + " out of bounds for length " + count);
        delete0(index, index + 1);
        return this;
    }

    public AbstractStringBuilder replace(int start, int end, String str) {
        delete0(start, end);
        insert0(start, str);
        return this;
    }

    public AbstractStringBuilder reverse() {
        reverse0();
        return this;
    }

    public void getChars(int srcBegin, int srcEnd, char[] dst, int dstBegin) {
        substring0(srcBegin, srcEnd).getChars(0, srcEnd - srcBegin, dst, dstBegin);
    }

    public String substring(int start) {
        return substring0(start, count);
    }

    @Override
    public CharSequence subSequence(int start, int end) {
        return substring0(start, end);
    }

    public String substring(int start, int end) {
        return substring0(start, end);
    }

    public AbstractStringBuilder insert(int index, char[] str, int offset, int len) {
        insert0(index, new String(str, offset, len));
        return this;
    }

    public AbstractStringBuilder insert(int offset, Object obj) {
        insert0(offset, String.valueOf(obj));
        return this;
    }

    public AbstractStringBuilder insert(int offset, String str) {
        insert0(offset, str == null ? "null" : str);
        return this;
    }

    public AbstractStringBuilder insert(int offset, char[] str) {
        insert0(offset, new String(str));
        return this;
    }

    public AbstractStringBuilder insert(int dstOffset, CharSequence s) {
        insert0(dstOffset, s == null ? "null" : s.toString());
        return this;
    }

    public AbstractStringBuilder insert(int dstOffset, CharSequence s, int start, int end) {
        insert0(dstOffset, (s == null ? "null" : s.toString()).substring(start, end));
        return this;
    }

    public AbstractStringBuilder insert(int offset, boolean b) {
        insert0(offset, String.valueOf(b));
        return this;
    }

    public AbstractStringBuilder insert(int offset, char c) {
        insert0(offset, String.valueOf(c));
        return this;
    }

    public AbstractStringBuilder insert(int offset, int i) {
        insert0(offset, String.valueOf(i));
        return this;
    }

    public AbstractStringBuilder insert(int offset, long l) {
        insert0(offset, String.valueOf(l));
        return this;
    }

    public AbstractStringBuilder insert(int offset, float f) {
        insert0(offset, String.valueOf(f));
        return this;
    }

    public AbstractStringBuilder insert(int offset, double d) {
        insert0(offset, String.valueOf(d));
        return this;
    }

    public AbstractStringBuilder repeat(CharSequence cs, int count) {
        if(count < 0)
            throw new IllegalArgumentException("count is negative: " + count);
        String s = (cs == null) ? "null" : cs.toString();
        while(count-- > 0)
            append0(s, 0, s.length());
        return this;
    }

    public int indexOf(String str) {
        return substring0(0, count).indexOf(str);
    }

    public int lastIndexOf(String str) {
        return substring0(0, count).lastIndexOf(str);
    }

    @Override
    public abstract String toString();

    public int capacity() {
        return value.length >> coder;
    }

    public void ensureCapacity(int minimumCapacity) {
        ensureCapacity0(minimumCapacity);
    }
}
