package java.io;

public class OutputStreamWriter extends Writer {
    private OutputStream out;
    private final boolean utf8;
    private int high;

    public OutputStreamWriter(OutputStream os) {
        if(os == null)
            throw new NullPointerException();
        out = os;
        utf8 = false;
    }

    public OutputStreamWriter(OutputStream os, String enc) throws UnsupportedEncodingException {
        if(os == null || enc == null)
            throw new NullPointerException();
        out = os;
        utf8 = InputStreamReader.isUtf8(enc);
    }

    private void writeChar(int c) throws IOException {
        if(!utf8) {
            out.write(c < 256 ? c : '?');
            return;
        }
        if(high != 0 && c >= 0xDC00 && c < 0xE000) {
            int cp = 0x10000 + ((high & 0x3FF) << 10) + (c & 0x3FF);
            high = 0;
            out.write(0xF0 | (cp >> 18));
            out.write(0x80 | ((cp >> 12) & 0x3F));
            out.write(0x80 | ((cp >> 6) & 0x3F));
            out.write(0x80 | (cp & 0x3F));
            return;
        }
        if(high != 0) {
            high = 0;
            out.write('?');
        }
        if(c >= 0xD800 && c < 0xDC00)
            high = c;
        else if(c < 0x80)
            out.write(c);
        else if(c < 0x800) {
            out.write(0xC0 | (c >> 6));
            out.write(0x80 | (c & 0x3F));
        }
        else {
            out.write(0xE0 | (c >> 12));
            out.write(0x80 | ((c >> 6) & 0x3F));
            out.write(0x80 | (c & 0x3F));
        }
    }

    @Override
    public void write(int c) throws IOException {
        synchronized(lock) {
            if(out == null)
                throw new IOException("Writer closed");
            writeChar(c & 0xFFFF);
        }
    }

    @Override
    public void write(char[] cbuf, int off, int len) throws IOException {
        synchronized(lock) {
            if(out == null)
                throw new IOException("Writer closed");
            if(off < 0 || len < 0 || off > cbuf.length - len)
                throw new IndexOutOfBoundsException();
            for(int i = 0; i < len; i++)
                writeChar(cbuf[off + i]);
        }
    }

    @Override
    public void flush() throws IOException {
        if(out == null)
            throw new IOException("Writer closed");
        out.flush();
    }

    @Override
    public void close() throws IOException {
        if(out != null)
            out.close();
        out = null;
    }
}
