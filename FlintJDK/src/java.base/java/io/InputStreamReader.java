package java.io;

/* Encodings: UTF-8, or ISO-8859-1 (the default, microedition.encoding) for everything else known. */
public class InputStreamReader extends Reader {
    private InputStream in;
    private final boolean utf8;
    private int pendingLow = -1;

    public InputStreamReader(InputStream is) {
        if(is == null)
            throw new NullPointerException();
        in = is;
        utf8 = false;
    }

    public InputStreamReader(InputStream is, String enc) throws UnsupportedEncodingException {
        if(is == null || enc == null)
            throw new NullPointerException();
        in = is;
        utf8 = isUtf8(enc);
    }

    static boolean isUtf8(String enc) throws UnsupportedEncodingException {
        String e = enc.toUpperCase();
        if(e.equals("UTF-8") || e.equals("UTF8"))
            return true;
        if(e.equals("ISO-8859-1") || e.equals("ISO8859_1") || e.equals("ISO8859-1") || e.equals("LATIN1") || e.equals("US-ASCII") || e.equals("ASCII"))
            return false;
        throw new UnsupportedEncodingException(enc);
    }

    private int readChar() throws IOException {
        if(pendingLow >= 0) {
            int c = pendingLow;
            pendingLow = -1;
            return c;
        }
        int b = in.read();
        if(!utf8 || b < 0x80)
            return b;
        int n = (b >= 0xF0) ? 3 : (b >= 0xE0) ? 2 : (b >= 0xC0) ? 1 : 0;
        if(n == 0)
            return 0xFFFD;
        int cp = b & (0x3F >> n);
        while(n-- > 0) {
            int c = in.read();
            if(c < 0 || (c & 0xC0) != 0x80)
                return 0xFFFD;
            cp = (cp << 6) | (c & 0x3F);
        }
        if(cp >= 0x10000) {
            cp -= 0x10000;
            pendingLow = 0xDC00 | (cp & 0x3FF);
            return 0xD800 | (cp >> 10);
        }
        return cp;
    }

    @Override
    public int read() throws IOException {
        synchronized(lock) {
            if(in == null)
                throw new IOException("Reader closed");
            return readChar();
        }
    }

    @Override
    public int read(char[] cbuf, int off, int len) throws IOException {
        synchronized(lock) {
            if(in == null)
                throw new IOException("Reader closed");
            if(off < 0 || len < 0 || off > cbuf.length - len)
                throw new IndexOutOfBoundsException();
            if(len == 0)
                return 0;
            int n = 0;
            while(n < len) {
                int c = readChar();
                if(c < 0)
                    break;
                cbuf[off + n++] = (char)c;
            }
            return (n == 0) ? -1 : n;
        }
    }

    @Override
    public boolean ready() throws IOException {
        if(in == null)
            throw new IOException("Reader closed");
        return pendingLow >= 0 || in.available() > 0;
    }

    @Override
    public boolean markSupported() {
        return in != null && in.markSupported();
    }

    @Override
    public void mark(int readAheadLimit) throws IOException {
        if(!markSupported())
            throw new IOException("mark() not supported");
        in.mark(utf8 ? readAheadLimit * 3 : readAheadLimit);
    }

    @Override
    public void reset() throws IOException {
        if(in == null)
            throw new IOException("Reader closed");
        pendingLow = -1;
        in.reset();
    }

    @Override
    public void close() throws IOException {
        if(in != null)
            in.close();
        in = null;
    }
}
