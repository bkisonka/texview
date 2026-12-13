/* texview_ansi backend implementation. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texview_ansi.h"

/* UTF-8: U+2580 UPPER HALF BLOCK, U+2584 LOWER HALF BLOCK */
static const char UPPER_HALF[] = "\xe2\x96\x80";
static const char LOWER_HALF[] = "\xe2\x96\x84";

struct tk_ansi {
    tk_ansi_cfg cfg;
};

tk_ansi *tk_ansi_create(const tk_ansi_cfg *cfg)
{
    if (!cfg || cfg->cell_w <= 0 || cfg->cell_h <= 0)
        return NULL;
    tk_ansi *a = (tk_ansi *)calloc(1, sizeof(*a));
    if (!a)
        return NULL;
    a->cfg = *cfg;
    return a;
}

void tk_ansi_destroy(tk_ansi *a)
{
    free(a);
}

/* Composite one channel over black: c * a / 255 with exact rounding. */
static unsigned char over_black(unsigned c, unsigned a)
{
    unsigned v = c * a;
    v += 128u;
    v += v >> 8;
    return (unsigned char)(v >> 8);
}

int tk_ansi_present(tk_ansi *a, const tk_view *v, const tk_canvas *tex,
                    tk_filter_t filter, int cols, int rows,
                    int (*write_fn)(void *ctx, const char *buf, size_t len),
                    void *ctx)
{
    if (!a || !write_fn)
        return -1;
    if (!v || cols <= 0 || rows <= 0)
        return 0;
    if (!tex || !tex->pixels || tex->w <= 0 || tex->h <= 0)
        return 0;
    if (tex->fmt != TK_FMT_RGBA8 && tex->fmt != TK_FMT_A8)
        return 0;
    if (tex->stride < (long long)tex->w * (tex->fmt == TK_FMT_RGBA8 ? 4 : 1))
        return 0;

    /* The ANSI image is cols x (2*rows) pixels of cell_w x cell_h/2 each. */
    int iw = cols;
    if (rows > (1 << 30))
        return -1; /* ih = rows * 2 must not overflow */
    int ih = rows * 2;

    /* Read the view state (opaque -> via placement). */
    tk_placement_t st;
    tk_view_placement(v, iw, ih, &st);
    double zoom = st.pw > 0 ? (double)iw / st.pw : 1.0;
    if (!(zoom > 0.0))
        zoom = 1.0;

    /* Aspect compensation: texels are square on display iff the window
     * aspect equals iw*cell_w / (ih*cell_h/2)... in device terms:
     * pw/ph == iw*cell_w / (rows*cell_h). Crop the view window (centered)
     * to that aspect when halves are non-square and distortion is off. */
    double px = st.px, py = st.py, pw = st.pw, ph = st.ph;
    if (!a->cfg.allow_distort && pw > 0.0 && ph > 0.0) {
        double target = ((double)iw * (double)a->cfg.cell_w) /
                        ((double)rows * (double)a->cfg.cell_h);
        double have = pw / ph;
        if (have > target) {
            /* window too wide: crop width */
            double nw = ph * target;
            px += (pw - nw) / 2.0;
            pw = nw;
        } else if (have < target) {
            double nh = pw / target;
            py += (ph - nh) / 2.0;
            ph = nh;
        }
    }

    /* Intermediate canvas: iw x ih RGBA, transparent background. */
    size_t stride = (size_t)iw * 4;
    unsigned char *buf = (unsigned char *)calloc(stride * (size_t)ih, 1);
    if (!buf)
        return -2;

    /* Temp view with the (possibly cropped) window: placement(iw, ih) of the
     * temp view must equal the desired window, so zoom = iw / pw. */
    tk_view *tv = tk_view_create();
    if (!tv) {
        free(buf);
        return -2;
    }
    tk_view_set_texture(tv, tex);
    tk_view_set_filter(tv, filter);
    tk_view_set_offset(tv, px, py);
    double z2 = pw > 0.0 ? (double)iw / pw : zoom;
    if (!(z2 > 0.0))
        z2 = zoom;
    tk_view_set_zoom(tv, z2);

    tk_canvas inter;
    inter.pixels = buf;
    inter.w = iw;
    inter.h = ih;
    inter.stride = (int)stride;
    inter.fmt = TK_FMT_RGBA8;
    tk_view_render(tv, &inter, 0, 0, iw, ih);
    tk_view_destroy(tv);

    /* Emit half-blocks: adjacent cells, rows joined with '\n'. */
    int rc = 0;
    char cell[96];
    for (int cy = 0; cy < rows && !rc; cy++) {
        for (int cx = 0; cx < cols && !rc; cx++) {
            const unsigned char *top = buf + (size_t)(cy * 2) * stride + (size_t)cx * 4;
            const unsigned char *bot = buf + (size_t)(cy * 2 + 1) * stride + (size_t)cx * 4;
            unsigned tr = over_black(top[0], top[3]), tg = over_black(top[1], top[3]),
                     tb = over_black(top[2], top[3]);
            unsigned br = over_black(bot[0], bot[3]), bg = over_black(bot[1], bot[3]),
                     bb = over_black(bot[2], bot[3]);
            int top_on = top[3] != 0;
            int bot_on = bot[3] != 0;

            int n;
            if (!top_on && !bot_on) {
                cell[0] = ' ';
                n = 1;
            } else if (top_on && !bot_on) {
                n = snprintf(cell, sizeof(cell),
                             "\x1b[38;2;%u;%u;%um%s\x1b[0m", tr, tg, tb, UPPER_HALF);
            } else if (!top_on && bot_on) {
                n = snprintf(cell, sizeof(cell),
                             "\x1b[38;2;%u;%u;%um%s\x1b[0m", br, bg, bb, LOWER_HALF);
            } else {
                n = snprintf(cell, sizeof(cell),
                             "\x1b[38;2;%u;%u;%u;48;2;%u;%u;%um%s\x1b[0m",
                             tr, tg, tb, br, bg, bb, UPPER_HALF);
            }
            if (n < 0 || (size_t)n >= sizeof(cell)) {
                rc = -1;
                break;
            }
            rc = write_fn(ctx, cell, (size_t)n);
        }
        if (!rc && cy + 1 < rows)
            rc = write_fn(ctx, "\n", 1);
    }
    free(buf);
    return rc;
}
