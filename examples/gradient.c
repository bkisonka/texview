/* Minimal texview example: gradient texture + all three backends.
 *
 * Usage: gradient [kitty|ansi|png|all]   (default: all)
 *   kitty : transmit + present via kitty graphics protocol -> stdout
 *   ansi  : half-block rendering -> stdout
 *   png   : writes gradient.png
 *   all   : ansi + kitty to stdout, png to file
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "texview.h"
#include "texview_ansi.h"
#include "texview_kitty.h"
#include "texview_png.h"

#define TEX_W 160
#define TEX_H 96

static int stdout_write(void *ctx, const char *buf, size_t len)
{
    FILE *out = (FILE *)ctx;
    return fwrite(buf, 1, len, out) == len ? 0 : -1;
}

/* Texture generator role (any external logic would do here). */
static void make_gradient(tk_canvas *tex)
{
    static unsigned char px[TEX_W * 4 * TEX_H]; /* static: fits the stack budget */
    tex->pixels = px;
    tex->w = TEX_W;
    tex->h = TEX_H;
    tex->stride = TEX_W * 4;
    tex->fmt = TK_FMT_RGBA8;
    for (int y = 0; y < TEX_H; y++) {
        for (int x = 0; x < TEX_W; x++) {
            unsigned char *p = px + (size_t)y * tex->stride + (size_t)x * 4;
            p[0] = (unsigned char)((x * 255) / (TEX_W - 1));
            p[1] = (unsigned char)((y * 255) / (TEX_H - 1));
            p[2] = (unsigned char)((x + y) % 256);
            p[3] = 255;
        }
    }
}

int main(int argc, char **argv)
{
    const char *mode = argc > 1 ? argv[1] : "all";

    tk_canvas tex;
    make_gradient(&tex);

    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 10.5, 6.25);
    tk_view_set_zoom(v, 1.0);

    int rc = 0;
    if (strcmp(mode, "ansi") == 0 || strcmp(mode, "all") == 0) {
        tk_ansi_cfg acfg;
        acfg.cell_w = 8;
        acfg.cell_h = 16;
        acfg.allow_distort = 0;
        tk_ansi *a = tk_ansi_create(&acfg);
        rc = a ? tk_ansi_present(a, v, &tex, TK_NEAREST, 60, 30, stdout_write, stdout) : -1;
        tk_ansi_destroy(a);
        fprintf(stdout, "\n");
    }
    if (!rc && (strcmp(mode, "kitty") == 0 || strcmp(mode, "all") == 0)) {
        tk_kitty_cfg kcfg;
        memset(&kcfg, 0, sizeof(kcfg));
        kcfg.write_fn = stdout_write;
        kcfg.ctx = stdout;
        kcfg.cell_w = 8;
        kcfg.cell_h = 16;
        kcfg.quiet = 1;
        tk_kitty *k = tk_kitty_create(&kcfg);
        rc = k ? tk_kitty_set_texture(k, &tex) : -1;
        if (!rc)
            rc = tk_kitty_present(k, v, 0, 0, 480, 480);
        tk_kitty_destroy(k);
    }
    if (!rc && (strcmp(mode, "png") == 0 || strcmp(mode, "all") == 0)) {
        rc = tk_png_write("gradient.png", &tex);
        if (!rc)
            fprintf(stderr, "gradient.png written\n");
    }

    tk_view_destroy(v);
    if (rc) {
        fprintf(stderr, "example failed: %d\n", rc);
        return 1;
    }
    return 0;
}
