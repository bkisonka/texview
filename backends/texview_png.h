/*
 * texview_png - headless PNG writer backend.
 *
 * Renders a tk_canvas into a PNG file. Serves as the reference oracle for
 * the core regression tests and for headless runs.
 *
 * Output is fully deterministic (no timestamps, no compression
 * randomness): RGBA8 -> color type 6, A8 -> color type 0 (grayscale mask),
 * bit depth 8, no interlace, filter 0, zlib stream built from stored
 * (uncompressed) deflate blocks - no external dependencies.
 */
#ifndef TEXVIEW_PNG_H
#define TEXVIEW_PNG_H

#include "texview.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Write canvas as a PNG file. Returns 0 on success, negative on invalid
 *  arguments (-1) or I/O error (-2). */
int tk_png_write(const char *path, const tk_canvas *cv);

#ifdef __cplusplus
}
#endif
#endif /* TEXVIEW_PNG_H */
