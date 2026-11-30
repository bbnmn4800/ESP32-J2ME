/* Fill n pixels with a big-endian 565 colour, 32 bits at a time. */
static inline void fill16(uint8_t *p, int n, int c565)
{
    uint32_t v = (uint32_t)((c565 & 0xFF) << 8 | ((c565 >> 8) & 0xFF));     /* as stored in memory */
    v |= v << 16;
    if (((uintptr_t)p & 2) && n > 0) { *(uint16_t *)p = (uint16_t)v; p += 2; n--; }
    uint32_t *w = (uint32_t *)p;
    while (n >= 16) {
        w[0] = v; w[1] = v; w[2] = v; w[3] = v; w[4] = v; w[5] = v; w[6] = v; w[7] = v;
        w += 8; n -= 16;
    }
    while (n >= 2) { *w++ = v; n -= 2; }
    if (n > 0) *(uint16_t *)w = (uint16_t)v;
}

static inline void hspan(uint8_t *buf, int bufW, const Clip *c, int y, int xa, int xb, int c565)
{
    if (y < c->y0 || y >= c->y1) return;
    if (xa < c->x0) xa = c->x0;
    if (xb >= c->x1) xb = c->x1 - 1;
    if (xa > xb) return;
    fill16(buf + 2 * (y * bufW + xa), xb - xa + 1, c565);
}

/* Even-odd scanline fill sampled at pixel centres (same rule as the old Java version). On scanline y an
 * edge (xa,ya)-(xb,yb) crosses at xa + trunc((2y+1-2ya) * (xb-xa) / (2yb-2ya)); the quotient and
 * remainder are stepped from line to line instead of dividing (64 bits) for every edge and line. */
typedef struct {
    int y0, y1;                     /* scanlines [y0, y1) the edge crosses */
    int x, sgn;                     /* crossing = x + sgn * q */
    int q, r, den, dq, dr;
    bool down;                      /* the numerator grows / shrinks from line to line */
} Edge;

static void fill_poly(uint8_t *buf, int bufW, const Clip *c, const int *xs, const int *ys, int n, int c565)
{
    int minY = ys[0], maxY = ys[0];
    for (int i = 1; i < n; i++) { if (ys[i] < minY) minY = ys[i]; if (ys[i] > maxY) maxY = ys[i]; }
    if (minY < c->y0) minY = c->y0;
    if (maxY > c->y1 - 1) maxY = c->y1 - 1;
    if (minY > maxY) return;
    Edge stackEdges[16];
    int stackCross[16];
    Edge *edges = stackEdges;
    int *cross = stackCross;
    if (n > 16) {
        edges = (Edge *)malloc((sizeof(Edge) + sizeof(int)) * (size_t)n);
        if (!edges) return;
        cross = (int *)(edges + n);
    }
    int m = 0;
    for (int i = 0; i < n; i++) {
        int j = (i + 1 == n) ? 0 : i + 1;
        int ya = ys[i], yb = ys[j];
        if (ya == yb) continue;
        int lo = ya < yb ? ya : yb, hi = ya < yb ? yb : ya;     /* crosses centre line y iff lo <= y < hi */
        int y0 = lo < minY ? minY : lo, y1 = hi > maxY + 1 ? maxY + 1 : hi;
        if (y0 >= y1) continue;
        Edge *e = &edges[m++];
        e->y0 = y0; e->y1 = y1;
        e->x = xs[i];
        int dx = xs[j] - xs[i];
        e->sgn = dx < 0 ? -1 : 1;
        uint32_t adx = dx < 0 ? 0u - (uint32_t)dx : (uint32_t)dx;
        uint32_t den = 2u * (uint32_t)(hi - lo);
        e->down = ya < yb;
        uint32_t num = e->down ? (uint32_t)(2 * y0 + 1 - 2 * ya) : (uint32_t)(2 * ya - (2 * y0 + 1));
        uint64_t prod = (uint64_t)num * adx;
        e->den = (int)den;
        if (prod <= 0xFFFFFFFFu) { e->q = (int)((uint32_t)prod / den); e->r = (int)((uint32_t)prod % den); }
        else { e->q = (int)(prod / den); e->r = (int)(prod - (uint64_t)(uint32_t)e->q * den); }
        uint32_t step = 2u * adx;
        e->dq = (int)(step / den);
        e->dr = (int)(step % den);
    }
    for (int y = minY; y <= maxY; y++) {
        int k = 0;
        for (int i = 0; i < m; i++) {
            Edge *e = &edges[i];
            if (y < e->y0 || y >= e->y1) continue;
            int v = e->x + (e->sgn < 0 ? -e->q : e->q);
            if (e->down) {
                e->q += e->dq; e->r += e->dr;
                if (e->r >= e->den) { e->r -= e->den; e->q++; }
            } else {
                e->q -= e->dq; e->r -= e->dr;
                if (e->r < 0) { e->r += e->den; e->q--; }
            }
            int b = k++ - 1;                            /* insertion sort */
            while (b >= 0 && cross[b] > v) { cross[b + 1] = cross[b]; b--; }
            cross[b + 1] = v;
        }
        for (int a = 0; a + 1 < k; a += 2) hspan(buf, bufW, c, y, cross[a], cross[a + 1], c565);
    }
    if (edges != stackEdges) free(edges);
}

