/* Test utilities implementation. */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

#ifndef TKV_GOLDEN_DIR
#define TKV_GOLDEN_DIR "."
#endif
#ifndef TKV_TMP_DIR
#define TKV_TMP_DIR "."
#endif

int tkv_check_count = 0;
int tkv_fail_count = 0;

void tkv_fail_at(const char *file, int line, const char *fmt, ...)
{
    va_list ap;
    tkv_fail_count++;
    fprintf(stderr, "FAIL %s:%d: ", file, line);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
}

int tkv_summary(const char *suite)
{
    printf("[%s] checks: %d, failed: %d -> %s\n", suite, tkv_check_count,
           tkv_fail_count, tkv_fail_count ? "FAILED" : "OK");
    return tkv_fail_count;
}

/* --- buffers --- */

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) {
        fprintf(stderr, "OOM in tests\n");
        abort();
    }
    return p;
}

tk_buf tk_buf_new(int w, int h)
{
    tk_buf b;
    b.w = w;
    b.h = h;
    b.px = (unsigned char *)xmalloc((size_t)w * 4 * (size_t)h);
    memset(b.px, 0, (size_t)w * 4 * (size_t)h);
    return b;
}

void tk_buf_free(tk_buf *b)
{
    free(b->px);
    b->px = NULL;
}

tk_canvas tk_buf_canvas(const tk_buf *b)
{
    tk_canvas c;
    c.pixels = b->px;
    c.w = b->w;
    c.h = b->h;
    c.stride = b->w * 4;
    c.fmt = TK_FMT_RGBA8;
    return c;
}

void tk_buf_fill(tk_buf *b, unsigned r, unsigned g, unsigned bl, unsigned a)
{
    for (int i = 0; i < b->w * b->h; i++) {
        b->px[i * 4 + 0] = (unsigned char)r;
        b->px[i * 4 + 1] = (unsigned char)g;
        b->px[i * 4 + 2] = (unsigned char)bl;
        b->px[i * 4 + 3] = (unsigned char)a;
    }
}

int tk_buf_equal(const tk_buf *a, const tk_buf *b)
{
    if (a->w != b->w || a->h != b->h)
        return 0;
    return memcmp(a->px, b->px, (size_t)a->w * 4 * (size_t)a->h) == 0;
}

unsigned char tk_buf_at(const tk_buf *b, int x, int y, int channel)
{
    return b->px[((size_t)y * (size_t)b->w + (size_t)x) * 4 + (size_t)channel];
}

/* --- fixtures --- */

tk_buf tk_buf_gradient(int w, int h)
{
    tk_buf b = tk_buf_new(w, h);
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            unsigned char *p = b.px + ((size_t)y * (size_t)w + (size_t)x) * 4;
            p[0] = (unsigned char)((x * 255) / (w > 1 ? w - 1 : 1));
            p[1] = (unsigned char)((y * 255) / (h > 1 ? h - 1 : 1));
            p[2] = (unsigned char)((x * 11 + y * 29) % 256);
            p[3] = (unsigned char)(100 + ((x * 7 + y * 13) % 156));
        }
    }
    return b;
}

tk_mask tk_mask_new(int w, int h)
{
    tk_mask m;
    m.w = w;
    m.h = h;
    m.px = (unsigned char *)xmalloc((size_t)w * (size_t)h);
    double cx = (w - 1) / 2.0, cy = (h - 1) / 2.0;
    double radius = (w < h ? w : h) / 2.0 - 0.7;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            double dx = x - cx, dy = y - cy;
            int inside = dx * dx + dy * dy <= radius * radius;
            m.px[(size_t)y * (size_t)w + (size_t)x] =
                inside ? (unsigned char)(((x / 2 + y / 2) % 3) ? 255 : 60) : 0;
        }
    }
    return m;
}

void tk_mask_free(tk_mask *m)
{
    free(m->px);
    m->px = NULL;
}

tk_canvas tk_mask_canvas(const tk_mask *m)
{
    tk_canvas c;
    c.pixels = m->px;
    c.w = m->w;
    c.h = m->h;
    c.stride = m->w;
    c.fmt = TK_FMT_A8;
    return c;
}

/* --- files --- */

static unsigned char *read_all(const char *path, size_t *len)
{
    FILE *fp = fopen(path, "rb");
    if (!fp)
        return NULL;
    if (fseek(fp, 0, SEEK_END) != 0) {
        fclose(fp);
        return NULL;
    }
    long sz = ftell(fp);
    if (sz < 0 || fseek(fp, 0, SEEK_SET) != 0) {
        fclose(fp);
        return NULL;
    }
    unsigned char *data = (unsigned char *)xmalloc((size_t)sz);
    if (fread(data, 1, (size_t)sz, fp) != (size_t)sz) {
        free(data);
        fclose(fp);
        return NULL;
    }
    fclose(fp);
    *len = (size_t)sz;
    return data;
}

int tk_file_equal(const char *a, const char *b)
{
    size_t la, lb;
    unsigned char *da = read_all(a, &la);
    unsigned char *db = read_all(b, &lb);
    int eq = da && db && la == lb && memcmp(da, db, la) == 0;
    free(da);
    free(db);
    return eq;
}

void tk_file_copy(const char *src, const char *dst)
{
    size_t len;
    unsigned char *data = read_all(src, &len);
    if (!data) {
        fprintf(stderr, "cannot read %s\n", src);
        abort();
    }
    FILE *fp = fopen(dst, "wb");
    if (!fp || fwrite(data, 1, len, fp) != len) {
        fprintf(stderr, "cannot write %s\n", dst);
        abort();
    }
    fclose(fp);
    free(data);
}

/* --- golden helpers --- */

const char *tk_golden_path(const char *name)
{
    static char buf[512];
    snprintf(buf, sizeof(buf), "%s/%s", TKV_GOLDEN_DIR, name);
    return buf;
}

const char *tk_tmp_path(const char *name)
{
    static char buf[512];
    snprintf(buf, sizeof(buf), "%s/%s", TKV_TMP_DIR, name);
    return buf;
}

void tk_golden_check(const char *name, const char *produced, int update)
{
    const char *golden = tk_golden_path(name);
    tkv_check_count++;
    if (update) {
        tk_file_copy(produced, golden);
        return;
    }
    if (!tk_file_equal(golden, produced))
        tkv_fail_at(__FILE__, __LINE__, "golden mismatch: %s", name);
}

/* --- capture --- */

int tk_cap_write(void *ctx, const char *buf, size_t len)
{
    tk_cap *c = (tk_cap *)ctx;
    if (c->len + len > c->cap) {
        size_t ncap = c->cap ? c->cap * 2 : 1024;
        while (ncap < c->len + len)
            ncap *= 2;
        unsigned char *nd = (unsigned char *)realloc(c->data, ncap);
        if (!nd)
            return -1;
        c->data = nd;
        c->cap = ncap;
    }
    memcpy(c->data + c->len, buf, len);
    c->len += len;
    return 0;
}

void tk_cap_free(tk_cap *c)
{
    free(c->data);
    memset(c, 0, sizeof(*c));
}

void tk_cap_clear(tk_cap *c)
{
    c->len = 0;
}

unsigned tk_cap_count(const tk_cap *c, const char *needle)
{
    unsigned n = 0;
    size_t nl = strlen(needle);
    if (nl == 0 || c->len < nl)
        return 0;
    for (size_t i = 0; i + nl <= c->len; i++) {
        if (memcmp(c->data + i, needle, nl) == 0)
            n++;
    }
    return n;
}

/* --- pixel diff --- */

tk_diff tk_diff_buf(const tk_buf *a, const tk_buf *b)
{
    tk_diff d;
    d.found = 0;
    d.x0 = d.y0 = d.x1 = d.y1 = 0;
    if (a->w != b->w || a->h != b->h)
        return d;
    for (int y = 0; y < a->h; y++) {
        for (int x = 0; x < a->w; x++) {
            const unsigned char *pa = a->px + ((size_t)y * (size_t)a->w + (size_t)x) * 4;
            const unsigned char *pb = b->px + ((size_t)y * (size_t)b->w + (size_t)x) * 4;
            if (memcmp(pa, pb, 4) != 0) {
                if (!d.found) {
                    d.found = 1;
                    d.x0 = d.x1 = x;
                    d.y0 = d.y1 = y;
                } else {
                    if (x < d.x0)
                        d.x0 = x;
                    if (y < d.y0)
                        d.y0 = y;
                    if (x > d.x1)
                        d.x1 = x;
                    if (y > d.y1)
                        d.y1 = y;
                }
            }
        }
    }
    d.x1 += 1; /* make half-open */
    d.y1 += 1;
    return d;
}
