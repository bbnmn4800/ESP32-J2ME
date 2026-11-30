static inline void hspan(uint8_t *buf, int bufW, const Clip *c, int y, int xa, int xb, int c565)
{
    if (y < c->y0 || y >= c->y1) return;
    if (xa < c->x0) xa = c->x0;
    if (xb >= c->x1) xb = c->x1 - 1;
    if (xa > xb) return;
    uint8_t hi = (uint8_t)(c565 >> 8), lo = (uint8_t)c565;
    uint8_t *p = buf + 2 * (y * bufW + xa);
    for (int x = xa; x <= xb; x++) { *p++ = hi; *p++ = lo; }
}

/* Even-odd scanline fill sampled at pixel centres (same rule as the old Java version). */
static void fill_poly(uint8_t *buf, int bufW, const Clip *c, const int *xs, const int *ys, int n, int c565)
{
    int minY = ys[0], maxY = ys[0];
    for (int i = 1; i < n; i++) { if (ys[i] < minY) minY = ys[i]; if (ys[i] > maxY) maxY = ys[i]; }
    if (minY < c->y0) minY = c->y0;
    if (maxY > c->y1 - 1) maxY = c->y1 - 1;
    int stackCross[32];
    int *cross = n <= 32 ? stackCross : (int *)malloc(sizeof(int) * n);
    if (!cross) return;
    for (int y = minY; y <= maxY; y++) {
        int k = 0, sy2 = 2 * y + 1;
        for (int i = 0; i < n; i++) {
            int j = (i + 1 == n) ? 0 : i + 1;
            int ya = 2 * ys[i], yb = 2 * ys[j];
            if ((ya <= sy2 && yb > sy2) || (yb <= sy2 && ya > sy2)) {
                int xa = xs[i], xb = xs[j];
                cross[k++] = xa + (int)((int64_t)(sy2 - ya) * (xb - xa) / (yb - ya));
            }
        }
        for (int a = 1; a < k; a++) {
            int v = cross[a], b = a - 1;
            while (b >= 0 && cross[b] > v) { cross[b + 1] = cross[b]; b--; }
            cross[b + 1] = v;
        }
        for (int a = 0; a + 1 < k; a += 2) hspan(buf, bufW, c, y, cross[a], cross[a + 1], c565);
    }
    if (cross != stackCross) free(cross);
}

