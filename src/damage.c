/* texview core: geometric damage tracking.
 *
 * The damage rectangle is a cheap geometric over-approximation of the set of
 * canvas pixels whose content differs from the previous render:
 *   - identical view parameters and output rectangle -> empty;
 *   - offset/zoom moved -> bounding box of the union of both placements
 *     (mapped from texture space into canvas space), +1 texel margin when
 *     bilinear filtering is involved (its samples reach 0.5 texel beyond);
 *   - texture pointer, filter, A8 color or output rectangle changed ->
 *     union of the previous and current output rectangles;
 *   - a render with tracking disabled resets comparability, so the next
 *     tracked render reports its full output rectangle.
 * Limitation (by design): if the caller mutates texture memory
 * in place without changing the tk_canvas pointer, the core cannot notice.
 */
#include <math.h>

#include "internal.h"

int tkv_bpp(tk_fmt_t fmt)
{
    return (fmt == TK_FMT_RGBA8) ? 4 : 1;
}

/* Half-open rectangle [x0,x1) x [y0,y1); may be empty. Coordinates are kept
 * in long long so that degenerate dx+dw combinations cannot overflow. */
typedef struct {
    long long x0, y0, x1, y1;
} tkv_rect_ll;

static int rect_empty(const tkv_rect_ll *r)
{
    return r->x1 <= r->x0 || r->y1 <= r->y0;
}

/* Clip an output rectangle against a canvas of size dst->w x dst->h. */
static tkv_rect_ll clip_output(const tk_canvas *dst, int dx, int dy, int dw, int dh)
{
    tkv_rect_ll r;
    r.x0 = (dx > 0) ? (long long)dx : 0;
    r.y0 = (dy > 0) ? (long long)dy : 0;
    r.x1 = (long long)dx + (long long)dw;
    r.y1 = (long long)dy + (long long)dh;
    if (r.x1 > (long long)dst->w)
        r.x1 = dst->w;
    if (r.y1 > (long long)dst->h)
        r.y1 = dst->h;
    return r;
}

static void rect_union(tkv_rect_ll *acc, const tkv_rect_ll *b)
{
    if (rect_empty(b))
        return;
    if (rect_empty(acc)) {
        *acc = *b;
        return;
    }
    if (b->x0 < acc->x0)
        acc->x0 = b->x0;
    if (b->y0 < acc->y0)
        acc->y0 = b->y0;
    if (b->x1 > acc->x1)
        acc->x1 = b->x1;
    if (b->y1 > acc->y1)
        acc->y1 = b->y1;
}

/* Bound a double to [lo, hi] as a long long (NaN maps to lo). Only used on
 * values already reduced to canvas ranges, so the result always fits int. */
static long long dd2ll_clamp(double d, long long lo, long long hi)
{
    if (!(d > (double)lo))
        return lo;
    if (d >= (double)hi)
        return hi;
    return (long long)d;
}

/* Canvas-space coverage of the texture for a view state, clipped to the
 * canvas. Pixel cx is covered iff cx in [dx + (0-off)*z, dx + (w-off)*z).
 * Bilinear samples reach half a texel beyond a pixel's nearest texel, so the
 * coverage is grown by one texel on each side when that filter is in play. */
static tkv_rect_ll content_rect(const tk_canvas *tex,
                                double off_x, double off_y, double zoom,
                                tk_filter_t filter, int dx, int dy,
                                const tk_canvas *dst)
{
    double margin = (filter == TK_BILINEAR) ? zoom : 0.0;
    double cx0 = (double)dx + (0.0 - off_x) * zoom - margin;
    double cx1 = (double)dx + ((double)tex->w - off_x) * zoom + margin;
    double cy0 = (double)dy + (0.0 - off_y) * zoom - margin;
    double cy1 = (double)dy + ((double)tex->h - off_y) * zoom + margin;
    tkv_rect_ll r;
    r.x0 = dd2ll_clamp(ceil(cx0), 0, dst->w);
    r.x1 = dd2ll_clamp(ceil(cx1), 0, dst->w);
    r.y0 = dd2ll_clamp(ceil(cy0), 0, dst->h);
    r.y1 = dd2ll_clamp(ceil(cy1), 0, dst->h);
    return r;
}

static void store_prev(struct tk_view *v, const tk_canvas *dst,
                       int dx, int dy, int dw, int dh,
                       const tk_draw_opts_t *o)
{
    v->prev_valid = 1;
    v->prev_tex = v->tex;
    v->prev_filter = v->filter;
    v->prev_off_x = v->off_x;
    v->prev_off_y = v->off_y;
    v->prev_zoom = v->zoom;
    v->prev_dx = dx;
    v->prev_dy = dy;
    v->prev_dw = dw;
    v->prev_dh = dh;
    v->prev_r = o->r;
    v->prev_g = o->g;
    v->prev_b = o->b;
    if (dst) {
        tkv_rect_ll prev = clip_output(dst, dx, dy, dw, dh);
        v->prev_empty = rect_empty(&prev);
    } else {
        v->prev_empty = 1;
    }
}

static tk_rect_t to_tk_rect(const tkv_rect_ll *r)
{
    tk_rect_t t;
    if (rect_empty(r)) {
        t.x = 0;
        t.y = 0;
        t.w = 0;
        t.h = 0;
        t.empty = 1;
    } else {
        t.empty = 0;
        t.x = (int)r->x0;
        t.y = (int)r->y0;
        t.w = (int)(r->x1 - r->x0);
        t.h = (int)(r->y1 - r->y0);
    }
    return t;
}

void tkv_damage_after_render(struct tk_view *v, const tk_canvas *dst,
                             int dx, int dy, int dw, int dh, int track,
                             const tk_draw_opts_t *o)
{
    tk_rect_t result;
    result.x = 0;
    result.y = 0;
    result.w = 0;
    result.h = 0;
    result.empty = 1;

    if (!track) {
        v->damage = result;
        store_prev(v, dst, dx, dy, dw, dh, o);
        v->prev_valid = 0; /* a disabled render cannot be compared against */
        return;
    }

    if (dst && dst->pixels && dst->w > 0 && dst->h > 0 && dst->fmt == TK_FMT_RGBA8) {
        int comparable = v->prev_valid && v->prev_tex == v->tex &&
                         v->prev_filter == v->filter &&
                         v->prev_r == o->r && v->prev_g == o->g && v->prev_b == o->b &&
                         v->prev_dx == dx && v->prev_dy == dy &&
                         v->prev_dw == dw && v->prev_dh == dh;
        /* Exact !=/== comparisons are intentional: this is state identity
         * (did the caller change the view at all), not numeric tolerance. */
        int same_view = comparable && v->prev_off_x == v->off_x &&
                        v->prev_off_y == v->off_y && v->prev_zoom == v->zoom;

        if (same_view || (comparable && v->tex == NULL)) {
            /* Identical parameters and output rectangle (or nothing drawn at
             * all either time): nothing changed. (In-place mutation of
             * texture memory under the same pointer is invisible to
             * geometric tracking, by design.) */
        } else if (comparable) {
            /* View moved with everything else fixed: bounding box of both
             * placements, clipped to the output rectangle and the canvas. */
            tkv_rect_ll old_c = content_rect(v->tex, v->prev_off_x, v->prev_off_y,
                                             v->prev_zoom, v->prev_filter,
                                             v->prev_dx, v->prev_dy, dst);
            tkv_rect_ll new_c = content_rect(v->tex, v->off_x, v->off_y,
                                             v->zoom, v->filter, dx, dy, dst);
            tkv_rect_ll bbox = old_c;
            rect_union(&bbox, &new_c);
            tkv_rect_ll out = clip_output(dst, dx, dy, dw, dh);
            tkv_rect_ll r = bbox;
            /* intersect bbox with output rect */
            if (out.x0 > r.x0)
                r.x0 = out.x0;
            if (out.y0 > r.y0)
                r.y0 = out.y0;
            if (out.x1 < r.x1)
                r.x1 = out.x1;
            if (out.y1 < r.y1)
                r.y1 = out.y1;
            result = to_tk_rect(&r);
        } else {
            /* Texture, filter, color or output rectangle changed (or no
             * comparable previous render): union of output rectangles. */
            tkv_rect_ll out = clip_output(dst, dx, dy, dw, dh);
            tkv_rect_ll r = { 0, 0, 0, 0 };
            if (v->prev_valid && !v->prev_empty) {
                tkv_rect_ll prev = clip_output(dst, v->prev_dx, v->prev_dy,
                                               v->prev_dw, v->prev_dh);
                if (!rect_empty(&prev))
                    r = prev;
            }
            rect_union(&r, &out);
            result = to_tk_rect(&r);
        }
    }

    v->damage = result;
    store_prev(v, dst, dx, dy, dw, dh, o);
}
