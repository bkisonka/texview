/* ANSI backend string-golden tests: fixed cell, fixed fixtures, byte-exact
 * escape output.
 * Usage: test_ansi [--update]
 */
#include <stdio.h>
#include <string.h>

#include "util.h"
#include "texview_ansi.h"

static int g_update = 0;

static void golden_scenario(const char *name, int cell_w, int cell_h,
                            int allow_distort, double offx, double offy,
                            double zoom, int cols, int rows)
{
    tk_cap cap = { 0 };
    tk_ansi_cfg cfg;
    cfg.cell_w = cell_w;
    cfg.cell_h = cell_h;
    cfg.allow_distort = allow_distort;
    tk_ansi *a = tk_ansi_create(&cfg);
    TK_CHECK(a != NULL);

    tk_buf texb = tk_buf_gradient(12, 8);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, offx, offy);
    tk_view_set_zoom(v, zoom);

    char tmpname[128];
    snprintf(tmpname, sizeof(tmpname), "%s", tk_tmp_path(name));
    FILE *fp = fopen(tmpname, "wb");
    TK_CHECK(fp != NULL);
    TK_CHECK(tk_ansi_present(a, v, &tex, TK_NEAREST, cols, rows, tk_cap_write, &cap) == 0);
    fwrite(cap.data, 1, cap.len, fp);
    fclose(fp);
    tk_golden_check(name, tmpname, g_update);

    tk_ansi_destroy(a);
    tk_view_destroy(v);
    tk_buf_free(&texb);
    tk_cap_free(&cap);
}

static void test_goldens(void)
{
    /* square halves (8x16): no window correction */
    golden_scenario("ansi_basic.txt", 8, 16, 0, 1.5, 0.5, 1.0, 10, 6);
    /* zoom + fractional offset */
    golden_scenario("ansi_zoom.txt", 8, 16, 0, 2.25, -1.75, 1.5, 12, 5);
    /* strongly non-square halves (4x15): window correction kicks in */
    golden_scenario("ansi_aspect.txt", 4, 15, 0, 1.0, 1.0, 1.0, 9, 5);
    /* same inputs, distorted: window used as-is (differs from aspect run) */
    golden_scenario("ansi_distort.txt", 4, 15, 1, 1.0, 1.0, 1.0, 9, 5);
    /* bilinear filter */
    golden_scenario("ansi_bilinear.txt", 8, 16, 0, 0.5, 0.5, 2.0, 8, 4);
}

static void test_aspect_correction_active(void)
{
    /* cell 4x15: halves 4x7.5 -> strong aspect correction must alter the
     * output compared with the distorted run on the same inputs */
    tk_cap cap_a = { 0 }, cap_d = { 0 };
    tk_ansi_cfg cfg;
    cfg.cell_w = 4;
    cfg.cell_h = 15;

    tk_buf texb = tk_buf_gradient(12, 8);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 1.0, 1.0);

    cfg.allow_distort = 0;
    tk_ansi *a = tk_ansi_create(&cfg);
    TK_CHECK(tk_ansi_present(a, v, &tex, TK_NEAREST, 9, 5, tk_cap_write, &cap_a) == 0);
    tk_ansi_destroy(a);

    cfg.allow_distort = 1;
    a = tk_ansi_create(&cfg);
    TK_CHECK(tk_ansi_present(a, v, &tex, TK_NEAREST, 9, 5, tk_cap_write, &cap_d) == 0);
    tk_ansi_destroy(a);

    TK_CHECKF(cap_a.len != cap_d.len || memcmp(cap_a.data, cap_d.data, cap_a.len) != 0,
              "aspect-corrected output must differ from distorted");
    TK_CHECK(tk_cap_count(&cap_a, "\xe2\x96\x80") > 0);
    TK_CHECK(tk_cap_count(&cap_a, "\x1b[0m") > 0);

    tk_view_destroy(v);
    tk_buf_free(&texb);
    tk_cap_free(&cap_a);
    tk_cap_free(&cap_d);
}

static void test_transparent_cells(void)
{
    /* window mostly outside the texture: uncovered cells must be spaces
     * without any SGR */
    tk_cap cap = { 0 };
    tk_ansi_cfg cfg;
    cfg.cell_w = 8;
    cfg.cell_h = 16;
    cfg.allow_distort = 0;
    tk_ansi *a = tk_ansi_create(&cfg);
    TK_CHECK(a != NULL);

    tk_buf texb = tk_buf_gradient(4, 4);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, -20.0, 2.0); /* texture entirely left of the window */

    TK_CHECK(tk_ansi_present(a, v, &tex, TK_NEAREST, 8, 4, tk_cap_write, &cap) == 0);
    TK_CHECKF(cap.len == 8 * 4 + 3, /* 32 cells + 3 row separators */
              "all-transparent grid must be plain spaces, len=%zu", cap.len);
    int only_spaces = 1;
    for (size_t i = 0; i < cap.len; i++)
        if (cap.data[i] != ' ' && cap.data[i] != '\n')
            only_spaces = 0;
    TK_CHECK(only_spaces);

    tk_ansi_destroy(a);
    tk_view_destroy(v);
    tk_buf_free(&texb);
    tk_cap_free(&cap);
}

static void test_robustness(void)
{
    tk_ansi_cfg cfg;
    cfg.cell_w = 8;
    cfg.cell_h = 16;
    cfg.allow_distort = 0;
    tk_ansi *a = tk_ansi_create(&cfg);
    TK_CHECK(a != NULL);
    TK_CHECK(tk_ansi_create(NULL) == NULL);
    {
        tk_ansi_cfg bad = cfg;
        bad.cell_w = 0;
        TK_CHECK(tk_ansi_create(&bad) == NULL);
    }

    tk_buf texb = tk_buf_gradient(4, 4);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);

    TK_CHECK(tk_ansi_present(NULL, v, &tex, TK_NEAREST, 4, 4, tk_cap_write, NULL) == -1);
    TK_CHECK(tk_ansi_present(a, NULL, &tex, TK_NEAREST, 4, 4, tk_cap_write, NULL) == 0);
    TK_CHECK(tk_ansi_present(a, v, NULL, TK_NEAREST, 4, 4, tk_cap_write, NULL) == 0);
    TK_CHECK(tk_ansi_present(a, v, &tex, TK_NEAREST, 0, 4, tk_cap_write, NULL) == 0);
    {
        tk_canvas badtex = tex;
        badtex.fmt = (tk_fmt_t)77;
        TK_CHECK(tk_ansi_present(a, v, &badtex, TK_NEAREST, 4, 4, tk_cap_write, NULL) == 0);
    }
    tk_ansi_destroy(a);
    tk_ansi_destroy(NULL);
    tk_view_destroy(v);
    tk_buf_free(&texb);
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--update") == 0)
        g_update = 1;

    test_goldens();
    test_aspect_correction_active();
    test_transparent_cells();
    test_robustness();

    return tkv_summary("ansi");
}
