package javax.microedition.lcdui.game;

import javax.microedition.lcdui.Graphics;
import javax.microedition.lcdui.Image;

/** MIDP 2.0 TiledLayer. Tile 0 = empty, 1..N = static tiles (row by row in the image), negative = animated tile. */
public class TiledLayer extends Layer {
    private final int cols, rows;
    private int tileW, tileH, perRow, tiles;
    Image image;
    private int[] cells;                        // row * cols + column
    private int[] anim = new int[0];            // animated tile -> static tile

    public TiledLayer(int columns, int rows, Image image, int tileWidth, int tileHeight) {
        super(columns < 1 ? 0 : columns * tileWidth, rows < 1 ? 0 : rows * tileHeight);
        if (columns < 1 || rows < 1) throw new IllegalArgumentException();
        this.cols = columns;
        this.rows = rows;
        this.cells = new int[rows * columns];
        initTiles(image, tileWidth, tileHeight);
    }

    private void initTiles(Image img, int w, int h) {
        if (img == null) throw new NullPointerException();
        if (w < 1 || h < 1 || img.getWidth() % w != 0 || img.getHeight() % h != 0) throw new IllegalArgumentException();
        image = img; tileW = w; tileH = h;
        perRow = img.getWidth() / w;
        tiles = perRow * (img.getHeight() / h);
    }

    public void setStaticTileSet(Image img, int tileWidth, int tileHeight) {
        int old = tiles;
        initTiles(img, tileWidth, tileHeight);
        width = cols * tileW;
        height = rows * tileH;
        if (tiles < old) {                      // old indices may not exist any more
            for (int i = 0; i < cells.length; i++) cells[i] = 0;
            anim = new int[0];
        }
    }

    private void checkTile(int tile) {
        if (tile > tiles || (tile < 0 && -tile > anim.length)) throw new IndexOutOfBoundsException();
    }
    private int at(int col, int row) {
        if (col < 0 || col >= cols || row < 0 || row >= rows) throw new IndexOutOfBoundsException();
        return row * cols + col;
    }

    public void setCell(int col, int row, int tileIndex) {
        int i = at(col, row);
        checkTile(tileIndex);
        cells[i] = tileIndex;
    }
    public int getCell(int col, int row) { return cells[at(col, row)]; }
    public void fillCells(int col, int row, int numCols, int numRows, int tileIndex) {
        if (numCols < 0 || numRows < 0) throw new IllegalArgumentException();
        if (col < 0 || row < 0 || col + numCols > cols || row + numRows > rows) throw new IndexOutOfBoundsException();
        checkTile(tileIndex);
        for (int r = row; r < row + numRows; r++)
            for (int c = col; c < col + numCols; c++) cells[r * cols + c] = tileIndex;
    }
    public final int getColumns() { return cols; }
    public final int getRows() { return rows; }
    public final int getCellWidth() { return tileW; }
    public final int getCellHeight() { return tileH; }

    public int createAnimatedTile(int staticTileIndex) {
        if (staticTileIndex < 0 || staticTileIndex > tiles) throw new IndexOutOfBoundsException();
        int[] n = new int[anim.length + 1];
        System.arraycopy(anim, 0, n, 0, anim.length);
        n[anim.length] = staticTileIndex;
        anim = n;
        return -anim.length;                    // -1, -2, ...
    }
    public void setAnimatedTile(int animatedTileIndex, int staticTileIndex) {
        if (staticTileIndex < 0 || staticTileIndex > tiles) throw new IndexOutOfBoundsException();
        anim[-animatedTileIndex - 1] = staticTileIndex;
    }
    public int getAnimatedTile(int animatedTileIndex) { return anim[-animatedTileIndex - 1]; }

    int staticTile(int col, int row) { int t = cells[row * cols + col]; return t < 0 ? anim[-t - 1] : t; }
    int tileX(int tile) { return ((tile - 1) % perRow) * tileW; }
    int tileY(int tile) { return ((tile - 1) / perRow) * tileH; }

    public final void paint(Graphics g) {
        if (g == null) throw new NullPointerException();
        if (!visible) return;
        /* only the cells inside the clip */
        int left = g.getClipX() - x, top = g.getClipY() - y;
        int right = left + g.getClipWidth(), bottom = top + g.getClipHeight();
        if (right <= 0 || bottom <= 0 || left >= width || top >= height) return;
        int c1 = left <= 0 ? 0 : left / tileW, r1 = top <= 0 ? 0 : top / tileH;
        int c2 = right >= width ? cols : (right + tileW - 1) / tileW, r2 = bottom >= height ? rows : (bottom + tileH - 1) / tileH;
        int[] cl = cells;
        for (int r = r1; r < r2; r++) {
            int py = y + r * tileH, px = x + c1 * tileW;
            for (int i = r * cols + c1, e = r * cols + c2; i < e; i++, px += tileW) {
                int t = cl[i];
                if (t < 0) t = anim[-t - 1];
                if (t == 0) continue;
                g.drawRegion(image, ((t - 1) % perRow) * tileW, ((t - 1) / perRow) * tileH, tileW, tileH, 0, px, py, Graphics.TOP | Graphics.LEFT);
            }
        }
    }
}
