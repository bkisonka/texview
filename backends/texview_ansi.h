/*
 * texview_ansi - ANSI half-block fallback backend.
 *
 * Output convention (fixed by the golden tests):
 *   - one terminal cell carries two canvas pixels via U+2580: the TOP
 *     pixel becomes the foreground (SGR 38;2;r;g;b), the BOTTOM pixel the
 *     background (SGR 48;2;r;g;b); U+2584 is used when only the bottom
 *     half has color; fully transparent halves composite over black;
 *   - a cell with no color at all is a plain space; SGR is reset after
 *     every cell; rows are joined with '\n' (no trailing newline);
 *   - the displayed image is cols x (2*rows) pixels, each pixel shaped
 *     cell_w x cell_h/2 device pixels.
 *
 * Aspect handling: if cell_w != cell_h/2, half-block pixels are non-square
 * and a naive fill would distort texels. With allow_distort = 0 (default)
 * the backend compensates by adjusting the visible window to the true
 * aspect (a slightly smaller fragment is shown, centered on the view
 * window) and renders it through tk_view_render into an intermediate
 * cols x 2rows canvas; with allow_distort = 1 the window is used as-is
 * (stretched to the cell shape).
 *
 * Note: tk_view is opaque by design (the public API list stays minimal), so present()
 * takes the texture and filter explicitly alongside the view.
 */
#ifndef TEXVIEW_ANSI_H
#define TEXVIEW_ANSI_H

#include "texview.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Backend handle (opaque). */
typedef struct tk_ansi tk_ansi;

/** Initialization options. cell_w/cell_h must be > 0. */
typedef struct {
    int cell_w, cell_h;  /* terminal cell size in px */
    int allow_distort;   /* 0 = aspect-true window (default), 1 = stretch */
} tk_ansi_cfg;

/** Create a backend instance; NULL on bad args/OOM. */
tk_ansi *tk_ansi_create(const tk_ansi_cfg *cfg);

/** Destroy. */
void tk_ansi_destroy(tk_ansi *a);

/** Render the view fragment into cols x rows terminal cells and emit SGR +
 *  half-block sequences through write_fn(ctx, buf, len). tex/filter are
 *  the texture and filter of the view (passed explicitly; see note above).
 *  Returns 0 or the first non-zero write_fn result (negative). */
int tk_ansi_present(tk_ansi *a, const tk_view *v, const tk_canvas *tex,
                    tk_filter_t filter, int cols, int rows,
                    int (*write_fn)(void *ctx, const char *buf, size_t len),
                    void *ctx);

#ifdef __cplusplus
}
#endif
#endif /* TEXVIEW_ANSI_H */
