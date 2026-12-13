/* texview_kitty backend implementation. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texview_kitty.h"

#define KITTY_DEFAULT_CHUNK 4096u
#define CTRL_BUF 512

struct tk_kitty {
    tk_kitty_cfg cfg;
    size_t chunk;
    int next_id;
    int cur_id;
    const tk_canvas *cur_tex; /* last transmitted pointer (repeat = no-op) */
    int have_tex;
};

tk_kitty *tk_kitty_create(const tk_kitty_cfg *cfg)
{
    if (!cfg || !cfg->write_fn)
        return NULL;
    tk_kitty *k = (tk_kitty *)calloc(1, sizeof(*k));
    if (!k)
        return NULL;
    k->cfg = *cfg;
    size_t ch = cfg->chunk_bytes ? (size_t)cfg->chunk_bytes : KITTY_DEFAULT_CHUNK;
    if (ch > KITTY_DEFAULT_CHUNK)
        ch = KITTY_DEFAULT_CHUNK;
    ch -= ch % 4; /* non-final chunks must be multiples of 4 */
    if (ch == 0)
        ch = 4;
    k->chunk = ch;
    k->next_id = cfg->first_id > 0 ? cfg->first_id : 1;
    k->cur_id = 0;
    return k;
}

void tk_kitty_destroy(tk_kitty *k)
{
    free(k);
}

static int emit(tk_kitty *k, const char *buf, size_t len)
{
    return k->cfg.write_fn(k->cfg.ctx, buf, len);
}

static int emitf(tk_kitty *k, const char *fmt, ...)
{
    char buf[CTRL_BUF];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= sizeof(buf))
        return -1;
    return emit(k, buf, (size_t)n);
}

/* --- base64 --- */
static const char B64_ALPHABET[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t b64_encode(const unsigned char *src, size_t len, char *dst)
{
    size_t o = 0, i = 0;
    while (i + 3 <= len) {
        unsigned v = ((unsigned)src[i] << 16) | ((unsigned)src[i + 1] << 8) | src[i + 2];
        dst[o++] = B64_ALPHABET[(v >> 18) & 63u];
        dst[o++] = B64_ALPHABET[(v >> 12) & 63u];
        dst[o++] = B64_ALPHABET[(v >> 6) & 63u];
        dst[o++] = B64_ALPHABET[v & 63u];
        i += 3;
    }
    size_t rem = len - i;
    if (rem == 1) {
        unsigned v = (unsigned)src[i] << 16;
        dst[o++] = B64_ALPHABET[(v >> 18) & 63u];
        dst[o++] = B64_ALPHABET[(v >> 12) & 63u];
        dst[o++] = '=';
        dst[o++] = '=';
    } else if (rem == 2) {
        unsigned v = ((unsigned)src[i] << 16) | ((unsigned)src[i + 1] << 8);
        dst[o++] = B64_ALPHABET[(v >> 18) & 63u];
        dst[o++] = B64_ALPHABET[(v >> 12) & 63u];
        dst[o++] = B64_ALPHABET[(v >> 6) & 63u];
        dst[o++] = '=';
    }
    return o;
}

/* Convert texture pixels into the wire format (RGBA8 or RGB24), stride
 * aware. A8 masks are expanded with the configured mask color (white if
 * unset). */
static unsigned char *pack_pixels(const tk_canvas *t, int wire_rgb24,
                                  unsigned char mr, unsigned char mg, unsigned char mb,
                                  size_t *out_len)
{
    int rgb24 = wire_rgb24;
    size_t bpp = rgb24 ? 3 : 4;
    size_t n = (size_t)t->w * (size_t)t->h * bpp;
    unsigned char *buf = (unsigned char *)malloc(n);
    if (!buf)
        return NULL;

    size_t o = 0;
    for (int y = 0; y < t->h; y++) {
        const unsigned char *row = t->pixels + (size_t)y * (size_t)t->stride;
        for (int x = 0; x < t->w; x++) {
            if (t->fmt == TK_FMT_RGBA8) {
                const unsigned char *p = row + (size_t)x * 4;
                buf[o++] = p[0];
                buf[o++] = p[1];
                buf[o++] = p[2];
                if (!rgb24)
                    buf[o++] = p[3];
            } else {
                buf[o++] = mr;
                buf[o++] = mg;
                buf[o++] = mb;
                buf[o++] = row[x];
            }
        }
    }
    *out_len = o;
    return buf;
}

int tk_kitty_set_texture(tk_kitty *k, const tk_canvas *tex)
{
    if (!k)
        return -1;
    if (!tex || !tex->pixels || tex->w <= 0 || tex->h <= 0)
        return -1;
    if (tex->fmt != TK_FMT_RGBA8 && tex->fmt != TK_FMT_A8)
        return -1;
    if (tex->stride < (long long)tex->w * (tex->fmt == TK_FMT_RGBA8 ? 4 : 1))
        return -1;
    if (tex == k->cur_tex && k->have_tex)
        return 0; /* already transmitted (no-op by convention) */

    /* delete the previous image, then transmit fresh (convention, see .h) */
    int rc = 0;
    if (k->have_tex && k->cur_id > 0)
        rc = emitf(k, "\x1b_Ga=d,d=i,i=%d,q=%d\x1b\\", k->cur_id, k->cfg.quiet);
    if (rc)
        return rc;

    /* Wire format follows the actual packing: rgb24 applies to RGBA8
     * sources only; A8 masks always travel as f=32 RGBA. */
    int wire_rgb24 = (k->cfg.rgb24 && tex->fmt == TK_FMT_RGBA8);
    unsigned char mr = k->cfg.mask_r ? k->cfg.mask_r : 255;
    unsigned char mg = k->cfg.mask_g ? k->cfg.mask_g : 255;
    unsigned char mb = k->cfg.mask_b ? k->cfg.mask_b : 255;

    size_t raw_len = 0;
    unsigned char *raw = pack_pixels(tex, wire_rgb24, mr, mg, mb, &raw_len);
    if (!raw)
        return -2;
    size_t b64_cap = ((raw_len + 2) / 3) * 4;
    char *b64 = (char *)malloc(b64_cap);
    if (!b64) {
        free(raw);
        return -2;
    }
    size_t b64_len = b64_encode(raw, raw_len, b64);
    free(raw);

    int id = k->next_id++;
    int f = wire_rgb24 ? 24 : 32;
    size_t pos = 0;
    int first = 1;
    do {
        size_t n = b64_len - pos;
        if (n > k->chunk)
            n = k->chunk;
        int last = (pos + n >= b64_len);
        if (first) {
            rc = emitf(k, "\x1b_Ga=t,f=%d,s=%d,v=%d,i=%d,q=%d,m=%d;",
                       f, tex->w, tex->h, id, k->cfg.quiet, last ? 0 : 1);
            first = 0;
        } else {
            rc = emitf(k, "\x1b_Gm=%d;", last ? 0 : 1);
        }
        if (!rc)
            rc = emit(k, b64 + pos, n);
        if (!rc)
            rc = emit(k, "\x1b\\", 2);
        if (rc) {
            free(b64);
            return rc;
        }
        pos += n;
    } while (pos < b64_len);
    free(b64);

    k->cur_id = id;
    k->cur_tex = tex;
    k->have_tex = 1;
    return 0;
}

static long clamp_long(double d, long lo, long hi)
{
    if (!(d > (double)lo)) /* also catches NaN */
        return lo;
    if (d >= (double)hi)
        return hi;
    return lround(d);
}

int tk_kitty_present(tk_kitty *k, const tk_view *v, int dx, int dy, int dw, int dh)
{
    if (!k)
        return -1;
    if (!v || !k->have_tex || dw <= 0 || dh <= 0)
        return 0;
    int cw = k->cfg.cell_w, ch = k->cfg.cell_h;
    if (cw <= 0 || ch <= 0)
        return -1;
    long tw = k->cur_tex->w, th = k->cur_tex->h;

    tk_placement_t p;
    tk_view_placement(v, dw, dh, &p);

    /* source rectangle in texture pixels, clamped into the texture */
    long x = clamp_long(p.px, 0, tw);
    long y = clamp_long(p.py, 0, th);
    long w = clamp_long(p.pw, 0, tw - x);
    long h = clamp_long(p.ph, 0, th - y);
    if (w <= 0 || h <= 0)
        return 0; /* nothing visible */

    /* destination cells (protocol: X/Y are pixel offsets inside a cell) */
    /* cells (round the output rectangle up); computed in long long:
     * dw + cw - 1 must not overflow int for pathological dw */
    int col = dx / cw, row = dy / ch;
    int X = dx % cw, Y = dy % ch;
    if (col < 0) col = 0;
    if (row < 0) row = 0;
    if (X < 0) X = 0;
    if (Y < 0) Y = 0;
    int c = (int)(((long long)dw + cw - 1) / cw);
    int r = (int)(((long long)dh + ch - 1) / ch);

    int rc = emitf(k, "\x1b[%d;%dH", row + 1, col + 1); /* move cursor */
    if (!rc)
        rc = emitf(k,
                   "\x1b_Ga=p,i=%d,x=%ld,y=%ld,w=%ld,h=%ld,X=%d,Y=%d,c=%d,r=%d,C=1,q=%d\x1b\\",
                   k->cur_id, x, y, w, h, X, Y, c, r, k->cfg.quiet);
    return rc;
}

int tk_kitty_discard(tk_kitty *k)
{
    if (!k || !k->have_tex)
        return 0;
    int rc = emitf(k, "\x1b_Ga=d,d=i,i=%d,q=%d\x1b\\", k->cur_id, k->cfg.quiet);
    if (!rc) {
        k->have_tex = 0;
        k->cur_tex = NULL;
        k->cur_id = 0;
    }
    return rc;
}
