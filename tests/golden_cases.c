/* Golden test case table: rendering matrix.
 *
 * Covers filters x zooms {1, 0.5, 2.5, 0.013} x offsets {0, fractional,
 * negative, fully-outside} x format paths {RGBA->RGBA, A8->RGBA, clipped}.
 * Texture fixtures: RGBA gradient 32x24 (semi-transparent pattern), A8
 * disc mask 16x16.
 */
#include <stdlib.h>

#include "golden_cases.h"

static const tk_golden_case CASES[] = {
    /* nearest, RGBA -> RGBA */
    { "n_z100_o000", TK_NEAREST, 1.0, 0.0, 0.0, 0, 0, 48, 32 },
    { "n_z100_ofrac", TK_NEAREST, 1.0, 3.5, -2.25, 0, 0, 48, 32 },
    { "n_z100_oneg", TK_NEAREST, 1.0, -7.0, -9.0, 0, 0, 48, 32 },
    { "n_z100_ofar", TK_NEAREST, 1.0, 60.0, -40.0, 0, 0, 48, 32 },
    { "n_z050_o000", TK_NEAREST, 0.5, 0.0, 0.0, 0, 0, 48, 32 },
    { "n_z050_ofrac", TK_NEAREST, 0.5, 3.5, -2.25, 0, 0, 48, 32 },
    { "n_z050_oneg", TK_NEAREST, 0.5, -7.0, -9.0, 0, 0, 48, 32 },
    { "n_z250_o000", TK_NEAREST, 2.5, 0.0, 0.0, 0, 0, 48, 32 },
    { "n_z250_ofrac", TK_NEAREST, 2.5, 3.5, -2.25, 0, 0, 48, 32 },
    { "n_z250_oneg", TK_NEAREST, 2.5, -7.0, -9.0, 0, 0, 48, 32 },
    { "n_z013_o000", TK_NEAREST, 0.013, 0.0, 0.0, 0, 0, 48, 32 },
    { "n_z013_ofrac", TK_NEAREST, 0.013, 3.5, -2.25, 0, 0, 48, 32 },
    { "n_z013_ofar", TK_NEAREST, 0.013, 60.0, -40.0, 0, 0, 48, 32 },
    { "n_z100_ofrac_clip", TK_NEAREST, 1.0, 3.5, -2.25, 0, 1, 48, 32 },
    { "n_z250_ofrac_clip", TK_NEAREST, 2.5, 3.5, -2.25, 0, 1, 48, 32 },
    { "n_z050_oneg_clip", TK_NEAREST, 0.5, -7.0, -9.0, 0, 1, 48, 32 },
    /* bilinear, RGBA -> RGBA */
    { "b_z100_o000", TK_BILINEAR, 1.0, 0.0, 0.0, 0, 0, 48, 32 },
    { "b_z100_ofrac", TK_BILINEAR, 1.0, 3.5, -2.25, 0, 0, 48, 32 },
    { "b_z100_oneg", TK_BILINEAR, 1.0, -7.0, -9.0, 0, 0, 48, 32 },
    { "b_z050_ofrac", TK_BILINEAR, 0.5, 3.5, -2.25, 0, 0, 48, 32 },
    { "b_z250_o000", TK_BILINEAR, 2.5, 0.0, 0.0, 0, 0, 48, 32 },
    { "b_z250_ofrac", TK_BILINEAR, 2.5, 3.5, -2.25, 0, 0, 48, 32 },
    { "b_z013_ofrac", TK_BILINEAR, 0.013, 3.5, -2.25, 0, 0, 48, 32 },
    { "b_z100_ofrac_clip", TK_BILINEAR, 1.0, 3.5, -2.25, 0, 1, 48, 32 },
    { "b_z050_oneg_clip", TK_BILINEAR, 0.5, -7.0, -9.0, 0, 1, 48, 32 },
    /* A8 -> RGBA */
    { "a8_n_z100_o000", TK_NEAREST, 1.0, 0.0, 0.0, 1, 0, 48, 32 },
    { "a8_n_z250_ofrac", TK_NEAREST, 2.5, 3.5, -2.25, 1, 0, 48, 32 },
    { "a8_b_z100_o000", TK_BILINEAR, 1.0, 0.0, 0.0, 1, 0, 48, 32 },
    { "a8_b_z250_ofrac", TK_BILINEAR, 2.5, 3.5, -2.25, 1, 0, 48, 32 },
    { "a8_n_z100_ofrac_clip", TK_NEAREST, 1.0, 3.5, -2.25, 1, 1, 48, 32 },
    { "a8_n_black_z100", TK_NEAREST, 1.0, 0.0, 0.0, 1, 0, 48, 32 },
};

static const int CASE_COUNT = (int)(sizeof(CASES) / sizeof(CASES[0]));

#define CLIP_X 10
#define CLIP_Y 6
#define CLIP_W 24
#define CLIP_H 18

const tk_golden_case *tk_golden_cases(int *count)
{
    *count = CASE_COUNT;
    return CASES;
}

void tk_golden_render(int index, tk_buf *out)
{
    const tk_golden_case *c = &CASES[index];

    tk_buf tex_buf = { 0 };
    tk_mask mask = { 0 };
    tk_canvas tex;

    if (c->fmt_a8) {
        mask = tk_mask_new(16, 16);
        tex = tk_mask_canvas(&mask);
    } else {
        tex_buf = tk_buf_gradient(32, 24);
        tex = tk_buf_canvas(&tex_buf);
    }

    *out = tk_buf_new(c->cw, c->ch);
    tk_canvas dst = tk_buf_canvas(out);

    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, c->offx, c->offy);
    tk_view_set_zoom(v, c->zoom);
    tk_view_set_filter(v, c->filter);

    if (c->clip) {
        if (c->fmt_a8) {
            tk_draw_opts_t opt;
            opt.r = 255;
            opt.g = 120;
            opt.b = 40;
            opt.track_damage = 1;
            tk_view_render_ex(v, &opt, &dst, CLIP_X, CLIP_Y, CLIP_W, CLIP_H);
        } else {
            tk_view_render(v, &dst, CLIP_X, CLIP_Y, CLIP_W, CLIP_H);
        }
    } else if (c->fmt_a8) {
        if (index == CASE_COUNT - 1) { /* "a8_n_black_z100": plain render = black */
            tk_view_render(v, &dst, 0, 0, c->cw, c->ch);
        } else {
            tk_draw_opts_t opt;
            opt.r = 255;
            opt.g = 120;
            opt.b = 40;
            opt.track_damage = 1;
            tk_view_render_ex(v, &opt, &dst, 0, 0, c->cw, c->ch);
        }
    } else {
        tk_view_render(v, &dst, 0, 0, c->cw, c->ch);
    }

    tk_view_destroy(v);
    tk_buf_free(&tex_buf);
    tk_mask_free(&mask);
}
