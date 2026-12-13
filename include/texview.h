/*
 * texview - embedded texture viewport renderer (public API).
 *
 * One component: render a fragment of a pixel texture into a target canvas
 * honoring scroll offset and zoom, and compute the damage region.
 *
 * Roles:
 *   - texture generator: any external logic producing a tk_canvas buffer;
 *   - texview core (this library): "texture + offset + zoom -> canvas fragment";
 *   - backend: thin adapter from the target canvas to the output medium.
 *
 * Coordinate model (canonical): the canvas is a window into texture space.
 * A canvas pixel (cx, cy) inside the output rectangle (dx, dy, dw, dh)
 * samples the texture point
 *     tx = (cx - dx) / zoom + offset_x
 *     ty = (cy - dy) / zoom + offset_y
 *
 * Ownership: tk_canvas is a non-owning descriptor. The library never owns
 * and never frees `pixels`. Whatever created the buffer frees it.
 *
 * Colors: straight (non-premultiplied) alpha everywhere. Blending is
 *     dst = src * src_a + dst * (1 - src_a)   (per color channel)
 *     dst_a = src_a + dst_a * (1 - src_a)     (alpha channel)
 *
 * Threading: no global state; distinct tk_view instances are independent.
 * All functions are NULL-tolerant (a NULL argument turns the call into a
 * no-op) so that invalid inputs never crash the library.
 */
#ifndef TEXVIEW_H
#define TEXVIEW_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Pixel formats. */
typedef enum {
    TK_FMT_RGBA8,   /* 32 bits per texel, byte order R,G,B,A */
    TK_FMT_A8       /* 8 bits: alpha only (glyph mask); RGB comes from tk_draw_opts_t */
} tk_fmt_t;

/** Non-owning pixel buffer descriptor (used for both texture and canvas). */
typedef struct {
    unsigned char *pixels;  /* pointer to data */
    int            w, h;    /* size in texels */
    int            stride;  /* bytes per row; must be >= w * bpp */
    tk_fmt_t       fmt;
} tk_canvas;

/** Texture filtering. */
typedef enum { TK_NEAREST = 0, TK_BILINEAR = 1 } tk_filter_t;

/** Viewer state descriptor (offset, zoom, filter, damage). Opaque. */
typedef struct tk_view tk_view;

/** Create a viewer. Initial state: offset (0,0), zoom 1.0, TK_NEAREST,
 *  no zoom range limits, no texture, empty damage. Returns NULL on OOM. */
tk_view *tk_view_create(void);

/** Destroy a viewer. NULL is allowed. Never frees texture memory. */
void     tk_view_destroy(tk_view *v);

/** Attach a texture (may be NULL = nothing to draw). The pointer is stored,
 *  the buffer is not copied; the caller must keep it alive until the texture
 *  is replaced or the viewer is destroyed. */
void tk_view_set_texture(tk_view *v, const tk_canvas *tex);

/** Set scroll offset in texture coordinates. Any double values are valid,
 *  including negative and out-of-texture; no rounding is applied here. */
void tk_view_set_offset (tk_view *v, double x, double y);

/** Set zoom: z > 0 and finite, 1.0 = 1:1. If a range is set, z is clamped
 *  into it. z <= 0 or non-finite z is ignored (no state change). */
void tk_view_set_zoom   (tk_view *v, double z);

/** Set texture filter. */
void tk_view_set_filter (tk_view *v, tk_filter_t f);

/** Zoom around an anchor point. anchor_* are canvas coordinates of the point
 *  that must stay put: the texture point currently under the anchor before
 *  the call remains under it afterwards (with the output rectangle offset
 *  taken as 0; the invariant holds for any fixed dx/dy across the call).
 *  The zoom is clamped to the configured range first, then the offset is
 *  recomputed so the invariant matches the effective zoom. z <= 0 or
 *  non-finite z is ignored. Equivalent to the atomic pair
 *  "recompute offset + set zoom". */
void tk_view_zoom_at(tk_view *v, double z, double anchor_x, double anchor_y);

/** Restrict zoom to [zmin, zmax]; 0.0 on a bound = do not limit on that side.
 *  Applies to later set_zoom/zoom_at calls; the current zoom is re-clamped. */
void tk_view_set_zoom_range(tk_view *v, double zmin, double zmax);

/** Visible rectangle in texture coordinates, for geometry queries
 *  (backends, scrollbars) without rendering. cw/ch are the canvas size. */
typedef struct {
    double px, py, pw, ph;  /* visible rect in texture coordinates */
} tk_placement_t;
void tk_view_placement(const tk_view *v, int cw, int ch, tk_placement_t *out);

/** Render into dst. dx,dy,dw,dh is the output rectangle in dst coordinates;
 *  everything is clipped to the intersection with dst. Pixels of dst that
 *  the texture does not cover are left untouched (never zeroed). Safe with
 *  dw/dh <= 0 and rectangles fully outside dst (no-op). */
void tk_view_render(const tk_view *v,
                    tk_canvas *dst, int dx, int dy, int dw, int dh);

/** Extended options: color for A8 textures, damage tracking switch. */
typedef struct {
    unsigned char r, g, b;      /* color of A8-texture texels */
    int           track_damage; /* 0 = do not track damage */
} tk_draw_opts_t;
void tk_view_render_ex(const tk_view *v, const tk_draw_opts_t *opt,
                       tk_canvas *dst, int dx, int dy, int dw, int dh);

/** Damage: rectangle of the canvas changed by the last tracked render.
 *  A geometric over-approximation of the actually changed pixel set:
 *  if view parameters and output rectangle equal the previous render's,
 *  damage is empty; if offset/zoom moved, it is the bounding box of both
 *  placements (+1 texel margin for bilinear); on texture, filter, color or
 *  output-rectangle change it is the union of both output rectangles. */
typedef struct {
    int x, y, w, h;  /* in dst coordinates; w,h <= 0 means "empty" */
    int empty;
} tk_rect_t;
void tk_view_last_damage(const tk_view *v, tk_rect_t *out);

/** Non-zero if the view (texture, offset, zoom, filter, range) was changed
 *  since the last render. Cleared by any render call. */
int tk_view_changed(const tk_view *v);

#ifdef __cplusplus
}
#endif
#endif /* TEXVIEW_H */
