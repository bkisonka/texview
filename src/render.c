/* texview core: rendering (nearest runs, bilinear, straight-alpha blending).
 *
 * Sampling conventions (fixed by the golden tests):
 *   - nearest: texel = floor(u + 0.5) with u = (c - d)/zoom + offset;
 *     rendering walks runs between half-texel interval boundaries instead of
 *     rounding per pixel, which guarantees uniform column/row widths for
 *     zoom >= 1 regardless of fractional offset;
 *   - bilinear: a pixel is inside the texture iff its nearest texel is
 *     (u in [-0.5, w-0.5)); inside, indices are clamped to the edges
 *     (clamp-to-edge); fully outside, the pixel is transparent and the
 *     destination is left untouched;
 *   - blending: straight alpha, dst = src*a + dst*(1-a), with exact integer
 *     division by 255 and rounding.
 */
#include <math.h>

#include "internal.h"

/* Exact round(v / 255) for v in [0, 255*255]. */
static unsigned char mix255(unsigned src, unsigned dst, unsigned a)
{
    unsigned v = src * a + dst * (255u - a);
    v += 128u;
    v += v >> 8;
    return (unsigned char)(v >> 8);
}

/* Straight-alpha "over" onto an RGBA8 destination pixel. */
static void blend_pixel(unsigned char *p, unsigned r, unsigned g, unsigned b, unsigned a)
{
    if (a == 0)
        return;
    if (a == 255) {
        p[0] = (unsigned char)r;
        p[1] = (unsigned char)g;
        p[2] = (unsigned char)b;
        p[3] = 255;
        return;
    }
    p[0] = mix255(r, p[0], a);
    p[1] = mix255(g, p[1], a);
    p[2] = mix255(b, p[2], a);
    /* out_a = a + dst_a * (1 - a) */
    unsigned va = a * 255u + (unsigned)p[3] * (255u - a);
    va += 128u;
    va += va >> 8;
    p[3] = (unsigned char)(va >> 8);
}

/* First canvas coordinate outside the run whose texel interval ends at the
 * real-coordinate boundary `bnd` (the half-texel crossing point). Guarded so
 * that huge offsets or infinities never overflow the int conversion. */
static int run_end(double bnd, int cur, int limit)
{
    if (!(bnd > (double)cur)) /* NaN or behind us: minimal step */
        return cur + 1;
    if (bnd >= (double)limit)
        return limit;
    int e = (int)ceil(bnd);
    if (e <= cur)
        e = cur + 1;
    if (e > limit)
        e = limit;
    return e;
}

/* Nearest: fill the clipped rectangle [x0,x1) x [y0,y1) by walking texel
 * runs. (dx,dy) is the unclipped output rectangle origin - the sampling
 * formula uses it, clipping must not shift content. */
void tkv_render_nearest(const struct tk_view *v, const tk_draw_opts_t *o,
                        tk_canvas *dst, int dx, int dy,
                        int x0, int y0, int x1, int y1)
{
    const tk_canvas *t = v->tex;
    const double z = v->zoom;
    const int th = t->h;
    const int tw = t->w;

    int y = y0;
    while (y < y1) {
        double uy = ((double)y - (double)dy) / z + v->off_y;
        double td = floor(uy + 0.5);
        double yb = (double)dy + (td + 0.5 - v->off_y) * z;
        int ye = run_end(yb, y, y1);
        if (td >= 0.0 && td < (double)th) {
            int ty = (int)td;
            const unsigned char *trow = t->pixels + (size_t)ty * (size_t)t->stride;
            int x = x0;
            while (x < x1) {
                double ux = ((double)x - (double)dx) / z + v->off_x;
                double sd = floor(ux + 0.5);
                double xb = (double)dx + (sd + 0.5 - v->off_x) * z;
                int xe = run_end(xb, x, x1);
                if (sd >= 0.0 && sd < (double)tw) {
                    int tx = (int)sd;
                    unsigned r, g, b, a;
                    if (t->fmt == TK_FMT_RGBA8) {
                        const unsigned char *p = trow + (size_t)tx * 4;
                        r = p[0];
                        g = p[1];
                        b = p[2];
                        a = p[3];
                    } else {
                        r = o->r;
                        g = o->g;
                        b = o->b;
                        a = trow[tx];
                    }
                    if (a != 0) {
                        for (int yy = y; yy < ye; yy++) {
                            unsigned char *dp = dst->pixels +
                                (size_t)yy * (size_t)dst->stride + (size_t)x * 4;
                            for (int xx = x; xx < xe; xx++, dp += 4)
                                blend_pixel(dp, r, g, b, a);
                        }
                    }
                }
                x = xe;
            }
        }
        y = ye;
    }
}

/* Bilinear weight interpolation of a channel: four texels around the point. */
static double interp4(double c00, double c10, double c01, double c11,
                      double fx, double fy)
{
    double top = (1.0 - fx) * c00 + fx * c10;
    double bot = (1.0 - fx) * c01 + fx * c11;
    return (1.0 - fy) * top + fy * bot;
}

static unsigned char to_byte(double d)
{
    long c = lround(d);
    if (c < 0)
        c = 0;
    if (c > 255)
        c = 255;
    return (unsigned char)c;
}

void tkv_render_bilinear(const struct tk_view *v, const tk_draw_opts_t *o,
                         tk_canvas *dst, int dx, int dy,
                         int x0, int y0, int x1, int y1)
{
    const tk_canvas *t = v->tex;
    const double z = v->zoom;
    const int th = t->h;
    const int tw = t->w;
    const int is_rgba = (t->fmt == TK_FMT_RGBA8);

    for (int y = y0; y < y1; y++) {
        double uy = ((double)y - (double)dy) / z + v->off_y;
        double nyd = floor(uy + 0.5);
        if (nyd < 0.0 || nyd >= (double)th)
            continue; /* row samples outside the texture: transparent, untouched */
        double fy = uy - floor(uy);
        int jy = (int)floor(uy); /* in [-1, th-1] */
        int jy0 = (jy < 0) ? 0 : jy;
        int jy1 = (jy + 1 < th) ? jy + 1 : th - 1;
        const unsigned char *row0 = t->pixels + (size_t)jy0 * (size_t)t->stride;
        const unsigned char *row1 = t->pixels + (size_t)jy1 * (size_t)t->stride;

        for (int x = x0; x < x1; x++) {
            double ux = ((double)x - (double)dx) / z + v->off_x;
            double nxd = floor(ux + 0.5);
            if (nxd < 0.0 || nxd >= (double)tw)
                continue;
            double fx = ux - floor(ux);
            int jx = (int)floor(ux);
            int jx0 = (jx < 0) ? 0 : jx;
            int jx1 = (jx + 1 < tw) ? jx + 1 : tw - 1;

            unsigned r, g, b, a;
            if (is_rgba) {
                const unsigned char *p00 = row0 + (size_t)jx0 * 4;
                const unsigned char *p10 = row0 + (size_t)jx1 * 4;
                const unsigned char *p01 = row1 + (size_t)jx0 * 4;
                const unsigned char *p11 = row1 + (size_t)jx1 * 4;
                r = to_byte(interp4(p00[0], p10[0], p01[0], p11[0], fx, fy));
                g = to_byte(interp4(p00[1], p10[1], p01[1], p11[1], fx, fy));
                b = to_byte(interp4(p00[2], p10[2], p01[2], p11[2], fx, fy));
                a = to_byte(interp4(p00[3], p10[3], p01[3], p11[3], fx, fy));
            } else {
                double m = interp4(row0[jx0], row0[jx1], row1[jx0], row1[jx1], fx, fy);
                r = o->r;
                g = o->g;
                b = o->b;
                a = to_byte(m);
            }
            blend_pixel(dst->pixels + (size_t)y * (size_t)dst->stride + (size_t)x * 4,
                        r, g, b, a);
        }
    }
}

void tk_view_render_ex(const tk_view *v, const tk_draw_opts_t *opt,
                       tk_canvas *dst, int dx, int dy, int dw, int dh)
{
    tk_draw_opts_t def;
    tk_view *mut = (tk_view *)v; /* API is const; bookkeeping state is mutable */

    if (!mut)
        return;
    if (!opt) {
        def.r = 0;
        def.g = 0;
        def.b = 0;
        def.track_damage = 1;
        opt = &def;
    }

    int dst_ok = dst && dst->pixels && dst->w > 0 && dst->h > 0 &&
                 dst->fmt == TK_FMT_RGBA8 &&
                 dst->stride >= (long long)dst->w * 4;

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    if (dst_ok && dw > 0 && dh > 0) {
        long long cx0 = (dx > 0) ? dx : 0;
        long long cy0 = (dy > 0) ? dy : 0;
        long long cx1 = (long long)dx + (long long)dw;
        long long cy1 = (long long)dy + (long long)dh;
        if (cx1 > (long long)dst->w)
            cx1 = dst->w;
        if (cy1 > (long long)dst->h)
            cy1 = dst->h;
        if (cx1 > cx0 && cy1 > cy0) {
            x0 = (int)cx0;
            y0 = (int)cy0;
            x1 = (int)cx1;
            y1 = (int)cy1;
            const tk_canvas *t = mut->tex;
            int tfmt_ok = t && (t->fmt == TK_FMT_RGBA8 || t->fmt == TK_FMT_A8);
            if (tfmt_ok && t->pixels && t->w > 0 && t->h > 0 &&
                t->stride >= (long long)t->w * tkv_bpp(t->fmt)) {
                if (mut->filter == TK_NEAREST)
                    tkv_render_nearest(mut, opt, dst, dx, dy, x0, y0, x1, y1);
                else
                    tkv_render_bilinear(mut, opt, dst, dx, dy, x0, y0, x1, y1);
            }
        }
    }

    tkv_damage_after_render(mut, dst_ok ? dst : NULL, dx, dy, dw, dh,
                            opt->track_damage, opt);
    mut->dirty = 0;
}

void tk_view_render(const tk_view *v, tk_canvas *dst, int dx, int dy, int dw, int dh)
{
    tk_draw_opts_t def;
    def.r = 0;
    def.g = 0;
    def.b = 0;
    def.track_damage = 1;
    tk_view_render_ex(v, &def, dst, dx, dy, dw, dh);
}
