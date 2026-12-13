/* texview internal declarations. Not part of the public API. */
#ifndef TEXVIEW_INTERNAL_H
#define TEXVIEW_INTERNAL_H

#include "texview.h"

/* Viewer state. The public API takes `const tk_view *` for render because
 * rendering is logically read-only over the view parameters; the damage and
 * dirty bookkeeping is mutable state reached through a const-cast. */
struct tk_view {
    const tk_canvas *tex;          /* may be NULL */
    double off_x, off_y;           /* texture coordinates */
    double zoom;                   /* > 0 */
    tk_filter_t filter;
    double zmin, zmax;             /* 0.0 = unlimited on that side */

    int dirty;                     /* for tk_view_changed */

    /* Damage bookkeeping: state of the previous tracked render. */
    int     prev_valid;            /* prev_* fields describe the previous tracked render */
    int     prev_empty;            /* previous output rect was empty (fully clipped) */
    int     prev_dx, prev_dy, prev_dw, prev_dh;
    double  prev_off_x, prev_off_y, prev_zoom;
    tk_filter_t prev_filter;
    const tk_canvas *prev_tex;
    unsigned char prev_r, prev_g, prev_b;

    tk_rect_t damage;              /* result of the last damage computation */
};

/* Bytes per texel for a format. */
int tkv_bpp(tk_fmt_t fmt);

/* Update damage state after a render attempt into dst with the output
 * rectangle (dx,dy,dw,dh). `track` == 0 resets comparability so the next
 * tracked render reports the full rectangle. dst may be NULL (invalid). */
void tkv_damage_after_render(struct tk_view *v, const tk_canvas *dst,
                             int dx, int dy, int dw, int dh, int track,
                             const tk_draw_opts_t *o);

/* Renderers (declared here to keep render.c single-purpose per filter). */
void tkv_render_nearest(const struct tk_view *v, const tk_draw_opts_t *o,
                        tk_canvas *dst, int dx, int dy,
                        int x0, int y0, int x1, int y1);
void tkv_render_bilinear(const struct tk_view *v, const tk_draw_opts_t *o,
                         tk_canvas *dst, int dx, int dy,
                         int x0, int y0, int x1, int y1);

#endif /* TEXVIEW_INTERNAL_H */
