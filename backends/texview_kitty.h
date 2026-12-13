/*
 * texview_kitty - kitty graphics protocol backend.
 *
 * Emits escape sequences through a caller-provided write callback; the
 * module never renders pixels itself and knows nothing about terminals
 * beyond the escape grammar.
 *
 * Convention choices (fixed here and in the tests):
 *   - Pixel data is transmitted UNCOMPRESSED (no o= key): the protocol
 *     allows raw RGB/RGBA, so no zlib dependency in this backend.
 *   - On texture change the previous image is deleted with a=d,d=i,i=<old>
 *     followed by a fresh a=t transmit under a new id.
 *   - Scroll/zoom is a placement-only a=p (x,y,w,h from tk_placement_t);
 *     the texture is never retransmitted on view changes.
 *   - The destination cell is set by moving the cursor (ESC[<r>;<c>H)
 *     before a=p; the placement carries C=1 so it does not move the cursor.
 *     X/Y carry the pixel offset inside the destination cell.
 *   - A8 textures are expanded to RGBA using the configured mask color.
 */
#ifndef TEXVIEW_KITTY_H
#define TEXVIEW_KITTY_H

#include <stddef.h>

#include "texview.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Backend handle (opaque). */
typedef struct tk_kitty tk_kitty;

/** Initialization options. write_fn/ctx are required; everything else has
 *  defaults (0 = default unless noted). */
typedef struct {
    int (*write_fn)(void *ctx, const char *buf, size_t len);
    void *ctx;
    int cell_w, cell_h;   /* terminal cell size in px (used by present) */
    int quiet;            /* q= value in escapes: 0 replies, 1 no OK replies */
    int rgb24;            /* 0 = f=32 RGBA, 1 = f=24 RGB (alpha dropped) */
    size_t chunk_bytes;   /* max base64 payload per chunk; 0 = 4096;
                             capped at 4096 and rounded down to a multiple of 4 */
    int first_id;         /* first kitty image id; 0 = 1 */
    unsigned char mask_r, mask_g, mask_b; /* color for A8 textures (default white) */
} tk_kitty_cfg;

/** Create a backend instance. NULL on OOM or missing write_fn. */
tk_kitty *tk_kitty_create(const tk_kitty_cfg *cfg);

/** Destroy. Does not delete the terminal-side image (call discard first). */
void tk_kitty_destroy(tk_kitty *k);

/** Transmit texture pixels (a=t, chunked). Replaces the previous image:
 *  a=d,d=i for the old id, then a new transmit. Passing the same texture
 *  pointer again is a no-op (already transmitted). Returns 0 or the first
 *  non-zero write_fn result (negative). */
int tk_kitty_set_texture(tk_kitty *k, const tk_canvas *tex);

/** Placement-only update (a=p): map the visible fragment of the view into
 *  cells. (dx,dy,dw,dh) is the output rectangle in canvas pixels, like
 *  tk_view_render; the source rectangle comes from tk_view_placement.
 *  Requires a prior successful set_texture. Never retransmits pixels. */
int tk_kitty_present(tk_kitty *k, const tk_view *v, int dx, int dy, int dw, int dh);

/** Delete the transmitted image (a=d,d=i). */
int tk_kitty_discard(tk_kitty *k);

#ifdef __cplusplus
}
#endif
#endif /* TEXVIEW_KITTY_H */
