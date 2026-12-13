/* Core tests: golden PNG matrix, coverage/untouched, clipping,
 * placement, zoom_at anchor series, zoom range, changed flag, damage
 * semantics with pixel-diff oracle, robustness, perf smoke (prints only).
 *
 * Usage: test_core [--update]  (--update regenerates golden PNGs)
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "golden_cases.h"
#include "util.h"
#include "texview_png.h"

static int g_update = 0;

/* ---------------------------------------------------------------- goldens */

static void test_goldens(void)
{
    int count;
    const tk_golden_case *cases = tk_golden_cases(&count);
    for (int i = 0; i < count; i++) {
        tk_buf out;
        tk_golden_render(i, &out);
        tk_canvas cv = tk_buf_canvas(&out);
        char name[128], tmp[160];
        snprintf(name, sizeof(name), "%s.png", cases[i].name);
        snprintf(tmp, sizeof(tmp), "%s", tk_tmp_path(name));
        TK_CHECKF(tk_png_write(tmp, &cv) == 0, "png write %s", name);
        tk_golden_check(name, tmp, g_update);
        tk_buf_free(&out);
    }
}

/* --------------------------------------- coverage & clipping */

static void test_coverage_untouched(void)
{
    tk_buf texb = tk_buf_gradient(32, 24);
    tk_canvas tex = tk_buf_canvas(&texb);

    /* Fully outside placement: canvas must be identical (not zeroed). */
    tk_buf c1 = tk_buf_new(48, 32);
    tk_buf_fill(&c1, 12, 34, 56, 78);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 1000.0, -500.0);
    tk_canvas d1 = tk_buf_canvas(&c1);
    tk_view_render(v, &d1, 0, 0, 48, 32);
    tk_buf ref = tk_buf_new(48, 32);
    tk_buf_fill(&ref, 12, 34, 56, 78);
    TK_CHECK(tk_buf_equal(&c1, &ref));
    tk_buf_free(&ref);
    tk_buf_free(&c1);
    tk_view_destroy(v);

    /* Sub-rectangle render: everything outside the rect keeps its fill. */
    tk_buf c2 = tk_buf_new(48, 32);
    tk_buf_fill(&c2, 1, 2, 3, 255);
    tk_buf c2_ref = tk_buf_new(48, 32);
    tk_buf_fill(&c2_ref, 1, 2, 3, 255);
    v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_canvas d2 = tk_buf_canvas(&c2);
    tk_view_render(v, &d2, 10, 6, 24, 18);
    int outside_touched = 0;
    for (int y = 0; y < 32 && !outside_touched; y++)
        for (int x = 0; x < 48 && !outside_touched; x++)
            if (x < 10 || x >= 34 || y < 6 || y >= 24)
                if (tk_buf_at(&c2, x, y, 3) != 255 ||
                    tk_buf_at(&c2, x, y, 0) != 1)
                    outside_touched = 1;
    TK_CHECK(!outside_touched);
    int inside_touched = 0;
    for (int y = 6; y < 24 && !inside_touched; y++)
        for (int x = 10; x < 34 && !inside_touched; x++)
            if (memcmp(c2.px + ((size_t)y * 48 + (size_t)x) * 4,
                       c2_ref.px + ((size_t)y * 48 + (size_t)x) * 4, 4) != 0)
                inside_touched = 1;
    TK_CHECK(inside_touched);
    tk_buf_free(&c2);
    tk_buf_free(&c2_ref);
    tk_view_destroy(v);

    tk_buf_free(&texb);
}

static void test_clip_degenerate(void)
{
    tk_buf texb = tk_buf_gradient(16, 16);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_buf c = tk_buf_new(32, 32);
    tk_canvas d = tk_buf_canvas(&c);

    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);

    tk_buf before = tk_buf_new(32, 32);
    memcpy(before.px, c.px, (size_t)32 * 4 * 32);

    tk_view_render(v, &d, 0, 0, 0, 32);      /* dw == 0 */
    tk_view_render(v, &d, 0, 0, 32, -1);     /* dh < 0 */
    tk_view_render(v, &d, -50, -50, 20, 20); /* fully outside */
    tk_view_render(v, &d, 30, 30, 100, 100); /* partially outside */
    tk_view_render(v, &d, 5, 5, 10, 10);
    TK_CHECK(!tk_buf_equal(&c, &before));    /* last two draws did something */

    tk_view_render_ex(v, NULL, &d, 20, 20, 4, 4); /* NULL opts = defaults */

    /* degenerate canvases and textures must not crash */
    tk_canvas bad = tk_buf_canvas(&c);
    bad.pixels = NULL;
    tk_view_render(v, &bad, 0, 0, 32, 32);
    bad = tk_buf_canvas(&c);
    bad.w = 0;
    tk_view_render(v, &bad, 0, 0, 32, 32);
    bad = tk_buf_canvas(&c);
    bad.stride = 4; /* too small */
    tk_view_render(v, &bad, 0, 0, 32, 32);
    bad = tk_buf_canvas(&c);
    bad.fmt = TK_FMT_A8; /* canvas must be RGBA8 */
    tk_view_render(v, &bad, 0, 0, 32, 32);

    tk_canvas badtex = tex;
    badtex.pixels = NULL;
    tk_view_set_texture(v, &badtex);
    tk_view_render(v, &d, 0, 0, 32, 32);
    badtex = tex;
    badtex.w = 0;
    tk_view_set_texture(v, &badtex);
    tk_view_render(v, &d, 0, 0, 32, 32);
    badtex = tex;
    badtex.fmt = (tk_fmt_t)99; /* unknown format -> texture rejected */
    tk_view_set_texture(v, &badtex);
    tk_view_render(v, &d, 0, 0, 32, 32);

    tk_view_destroy(v);
    tk_buf_free(&before);
    tk_buf_free(&c);
    tk_buf_free(&texb);
}

/* ------------------------------------------------------- placement & range */

static void test_placement(void)
{
    tk_view *v = tk_view_create();
    tk_view_set_offset(v, 3.0, 4.0);
    tk_view_set_zoom(v, 2.0);
    tk_placement_t p;
    tk_view_placement(v, 20, 10, &p);
    TK_CHECK(p.px == 3.0 && p.py == 4.0);
    TK_CHECK(p.pw == 10.0 && p.ph == 5.0);
    tk_view_set_zoom(v, 0.5);
    tk_view_placement(v, 20, 10, &p);
    TK_CHECK(p.pw == 40.0 && p.ph == 20.0);
    tk_view_placement(v, -5, 10, &p); /* degenerate canvas size */
    TK_CHECK(p.pw == 0.0);
    tk_view_placement(v, 20, 10, NULL); /* NULL out tolerated */
    tk_view_destroy(v);

    TK_CHECK(tk_view_changed(NULL) == 0);
    tk_view_placement(NULL, 5, 5, &p);
    TK_CHECK(p.px == 0.0 && p.pw == 0.0);
}

static void test_zoom_range(void)
{
    tk_view *v = tk_view_create();
    tk_view_set_zoom_range(v, 0.5, 4.0);
    tk_view_set_zoom(v, 10.0);
    {
        tk_placement_t p;
        tk_view_placement(v, 100, 100, &p);
        TK_CHECK(p.pw == 25.0); /* clamped to 4 */
    }
    tk_view_set_zoom(v, 0.1);
    {
        tk_placement_t p;
        tk_view_placement(v, 100, 100, &p);
        TK_CHECK(p.pw == 200.0); /* clamped to 0.5 */
    }
    tk_view_set_zoom(v, 0.0);  /* ignored */
    tk_view_set_zoom(v, -1.0); /* ignored */
    {
        tk_placement_t p;
        tk_view_placement(v, 100, 100, &p);
        TK_CHECK(p.pw == 200.0); /* still 0.5 */
    }
    tk_view_set_zoom_range(v, 0.0, 0.0); /* unlimited again */
    tk_view_set_zoom(v, 100.0);
    {
        tk_placement_t p;
        tk_view_placement(v, 100, 100, &p);
        TK_CHECK(p.pw == 1.0);
    }
    tk_view_destroy(v);

    /* zoom_at honors the range and keeps the anchor on the clamped zoom */
    tk_buf texb = tk_buf_gradient(32, 24);
    tk_canvas tex = tk_buf_canvas(&texb);
    v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, -15.0, 27.5);
    tk_view_set_zoom_range(v, 1.0, 2.0);
    const double ax = 7.3, ay = 4.6;
    double t_before_x = ax / 1.0 + (-15.0);
    double t_before_y = ay / 1.0 + 27.5;
    tk_view_zoom_at(v, 10.0, ax, ay); /* clamps to 2.0 */
    tk_placement_t p;
    tk_view_placement(v, 100, 100, &p);
    TK_CHECK(p.pw == 50.0); /* zoom == 2 */
    double t_after_x = ax / 2.0 + p.px;
    double t_after_y = ay / 2.0 + p.py;
    TK_CHECK(fabs(t_after_x - t_before_x) < 1e-9);
    TK_CHECK(fabs(t_after_y - t_before_y) < 1e-9);
    tk_view_destroy(v);
    tk_buf_free(&texb);
}

/* ----------------------------------- zoom_at invariant */

/* Read (offset, zoom) of an opaque view via placement: placement(1,1) gives
 * pw = 1/zoom. */
static void view_state(const tk_view *v, double *ox, double *oy, double *zoom)
{
    tk_placement_t p;
    tk_view_placement(v, 1, 1, &p);
    *zoom = 1.0 / p.pw;
    *ox = p.px;
    *oy = p.py;
}

static void check_zoom_series(double offx0, double offy0, double ax, double ay)
{
    static const double series[] = { 2.0, 1.0, 4.0, 0.5 };
    tk_view *v = tk_view_create();
    tk_view_set_offset(v, offx0, offy0);
    double z_prev = 1.0;
    for (size_t i = 0; i < sizeof(series) / sizeof(series[0]); i++) {
        double z = series[i];
        double ox, oy, zo;
        view_state(v, &ox, &oy, &zo);
        double t_before_x = ax / zo + ox;
        double t_before_y = ay / zo + oy;
        tk_view_zoom_at(v, z, ax, ay);
        view_state(v, &ox, &oy, &z_prev);
        double t_after_x = ax / z_prev + ox;
        double t_after_y = ay / z_prev + oy;
        TK_CHECKF(fabs(t_after_x - t_before_x) < 1e-9 && fabs(t_after_y - t_before_y) < 1e-9,
                  "anchor invariant off=(%.1f,%.1f) anchor=(%.1f,%.1f) step %d",
                  offx0, offy0, ax, ay, (int)i);
    }
    tk_view_destroy(v);
}

static void test_zoom_at_series(void)
{
    static const double anchors[][2] = {
        { 7.3, 4.6 }, { -3.2, 100.7 }, { 0.0, 0.0 }, { 15.0, 15.0 }
    };
    static const double offs[][2] = {
        { 0.0, 0.0 }, { 3.5, -2.25 }, { -15.0, 27.5 }, { 500.0, -800.25 }
    };
    for (size_t a = 0; a < sizeof(anchors) / sizeof(anchors[0]); a++)
        for (size_t o = 0; o < sizeof(offs) / sizeof(offs[0]); o++)
            check_zoom_series(offs[o][0], offs[o][1], anchors[a][0], anchors[a][1]);

    tk_view *v = tk_view_create();
    tk_view_set_offset(v, 1.0, 1.0);
    tk_view_zoom_at(v, 0.0, 5.0, 5.0);  /* ignored */
    tk_view_zoom_at(v, -2.0, 5.0, 5.0); /* ignored */
    double ox, oy, zo;
    view_state(v, &ox, &oy, &zo);
    TK_CHECK(zo == 1.0 && ox == 1.0 && oy == 1.0);
    tk_view_zoom_at(v, 3.0, 5.0, 5.0);
    view_state(v, &ox, &oy, &zo);
    TK_CHECK(zo == 3.0);
    TK_CHECK(fabs((5.0 / 1.0 + 1.0) - (5.0 / 3.0 + ox)) < 1e-12);
    tk_view_destroy(v);
}

/* ------------------------------------------------------ changed flag */

static void test_changed(void)
{
    tk_buf texb = tk_buf_gradient(8, 8);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_buf c = tk_buf_new(16, 16);
    tk_canvas d = tk_buf_canvas(&c);

    tk_view *v = tk_view_create();
    TK_CHECK(tk_view_changed(v) == 0);
    tk_view_set_offset(v, 1.0, 1.0);
    TK_CHECK(tk_view_changed(v) == 1);
    tk_view_render(v, &d, 0, 0, 16, 16);
    TK_CHECK(tk_view_changed(v) == 0);
    tk_view_set_zoom(v, 2.0);
    TK_CHECK(tk_view_changed(v) == 1);
    tk_view_render(v, &d, 0, 0, 16, 16);
    TK_CHECK(tk_view_changed(v) == 0);
    tk_view_set_texture(v, &tex);
    TK_CHECK(tk_view_changed(v) == 1);
    tk_view_render(v, &d, 0, 0, 16, 16);
    TK_CHECK(tk_view_changed(v) == 0);
    tk_view_set_filter(v, TK_BILINEAR);
    TK_CHECK(tk_view_changed(v) == 1);
    tk_view_render(v, &d, 0, 0, 16, 16);
    TK_CHECK(tk_view_changed(v) == 0);
    tk_view_set_zoom_range(v, 0.5, 2.0);
    TK_CHECK(tk_view_changed(v) == 1);
    tk_view_render(v, &d, 0, 0, 16, 16);
    TK_CHECK(tk_view_changed(v) == 0);
    tk_view_destroy(v);
    tk_buf_free(&c);
    tk_buf_free(&texb);
}

/* ------------------------------------------------------ damage semantics */

static int rect_contains(const tk_rect_t *outer, const tk_diff *inner)
{
    if (inner->found == 0)
        return 1; /* empty diff is contained anywhere */
    return outer->empty == 0 && outer->x <= inner->x0 && outer->y <= inner->y0 &&
           outer->x + outer->w >= inner->x1 && outer->y + outer->h >= inner->y1;
}

static void render_two_views(tk_buf *a, tk_buf *b, tk_rect_t *dmg,
                             double offx1, double offy1, double z1,
                             double offx2, double offy2, double z2)
{
    tk_buf texb = tk_buf_gradient(32, 24);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_filter(v, TK_NEAREST);

    *a = tk_buf_new(48, 32);
    tk_canvas da = tk_buf_canvas(a);
    tk_view_set_offset(v, offx1, offy1);
    tk_view_set_zoom(v, z1);
    tk_view_render(v, &da, 0, 0, 48, 32);
    tk_view_last_damage(v, dmg);

    *b = tk_buf_new(48, 32);
    tk_canvas db = tk_buf_canvas(b);
    tk_view_set_offset(v, offx2, offy2);
    tk_view_set_zoom(v, z2);
    tk_view_render(v, &db, 0, 0, 48, 32);
    tk_view_last_damage(v, dmg);

    tk_view_destroy(v);
    tk_buf_free(&texb);
}

static void test_damage(void)
{
    tk_buf texb = tk_buf_gradient(32, 24);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_buf c = tk_buf_new(48, 32);
    tk_canvas d = tk_buf_canvas(&c);
    tk_rect_t dmg;

    /* 1. identical re-render -> empty damage */
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 5.0, 5.0);
    tk_view_render(v, &d, 0, 0, 48, 32);
    tk_view_last_damage(v, &dmg);
    TK_CHECK(dmg.empty == 0 && dmg.w > 0);
    tk_view_render(v, &d, 0, 0, 48, 32);
    tk_view_last_damage(v, &dmg);
    TK_CHECKF(dmg.empty == 1, "identical re-render must give empty damage");
    tk_view_destroy(v);

    /* 2. pixel-diff oracle: offset shift */
    {
        tk_buf a, b;
        tk_rect_t dm;
        render_two_views(&a, &b, &dm, 5.0, 5.0, 1.0, 6.0, 5.0, 1.0);
        tk_diff df = tk_diff_buf(&a, &b);
        TK_CHECKF(df.found && rect_contains(&dm, &df),
                  "damage must cover shift diff: dmg=(%d,%d,%d,%d) diff=(%d,%d,%d,%d)",
                  dm.x, dm.y, dm.w, dm.h, df.x0, df.y0, df.x1 - df.x0, df.y1 - df.y0);
        tk_buf_free(&a);
        tk_buf_free(&b);
    }
    /* fractional shift */
    {
        tk_buf a, b;
        tk_rect_t dm;
        render_two_views(&a, &b, &dm, 5.0, 5.0, 1.0, 5.5, 4.75, 1.0);
        tk_diff df = tk_diff_buf(&a, &b);
        TK_CHECK(rect_contains(&dm, &df));
        tk_buf_free(&a);
        tk_buf_free(&b);
    }
    /* zoom change */
    {
        tk_buf a, b;
        tk_rect_t dm;
        render_two_views(&a, &b, &dm, 5.0, 5.0, 1.0, 5.0, 5.0, 1.5);
        tk_diff df = tk_diff_buf(&a, &b);
        TK_CHECK(rect_contains(&dm, &df));
        tk_buf_free(&a);
        tk_buf_free(&b);
    }
    /* shift with partially off-canvas coverage: damage stays in canvas */
    {
        tk_buf a, b;
        tk_rect_t dm;
        render_two_views(&a, &b, &dm, -30.0, -30.0, 1.0, -28.0, -28.0, 1.0);
        tk_diff df = tk_diff_buf(&a, &b);
        TK_CHECK(rect_contains(&dm, &df));
        TK_CHECK(dm.x >= 0 && dm.y >= 0 && dm.x + dm.w <= 48 && dm.y + dm.h <= 32);
        tk_buf_free(&a);
        tk_buf_free(&b);
    }

    /* 3. output rectangle change -> union of both rects */
    v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 5.0, 5.0);
    tk_view_render(v, &d, 0, 0, 48, 32);
    tk_view_render(v, &d, 10, 10, 20, 20);
    tk_view_last_damage(v, &dmg);
    TK_CHECKF(!dmg.empty && dmg.x == 0 && dmg.y == 0 && dmg.w == 48 && dmg.h == 32,
              "rect change damage must be union, got (%d,%d,%d,%d)",
              dmg.x, dmg.y, dmg.w, dmg.h);
    tk_view_destroy(v);

    /* 4. track_damage = 0 -> empty and reset comparability */
    v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 5.0, 5.0);
    {
        tk_draw_opts_t on;
        tk_draw_opts_t off;
        on.r = 0;
        on.g = 0;
        on.b = 0;
        on.track_damage = 1;
        off = on;
        off.track_damage = 0;
        tk_view_render_ex(v, &on, &d, 0, 0, 48, 32);
        tk_view_last_damage(v, &dmg);
        TK_CHECK(dmg.empty == 0);
        tk_view_render_ex(v, &off, &d, 0, 0, 48, 32);
        tk_view_last_damage(v, &dmg);
        TK_CHECKF(dmg.empty == 1, "untracked render must give empty damage");
        tk_view_render_ex(v, &on, &d, 0, 0, 48, 32);
        tk_view_last_damage(v, &dmg);
        TK_CHECKF(!dmg.empty && dmg.x == 0 && dmg.y == 0 && dmg.w == 48 && dmg.h == 32,
                  "after untracked render damage must cover full rect");
    }
    tk_view_destroy(v);

    /* 5. filter change -> full union */
    v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 5.0, 5.0);
    tk_view_set_filter(v, TK_NEAREST);
    tk_view_render(v, &d, 0, 0, 48, 32);
    tk_view_set_filter(v, TK_BILINEAR);
    tk_view_render(v, &d, 0, 0, 48, 32);
    tk_view_last_damage(v, &dmg);
    TK_CHECKF(!dmg.empty && dmg.x == 0 && dmg.y == 0 && dmg.w == 48 && dmg.h == 32,
              "filter change damage must be full rect");
    tk_view_destroy(v);

    /* 6. texture change -> full union */
    tk_buf texb2 = tk_buf_gradient(16, 16);
    tk_canvas tex2 = tk_buf_canvas(&texb2);
    v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 5.0, 5.0);
    tk_view_render(v, &d, 0, 0, 48, 32);
    tk_view_set_texture(v, &tex2);
    tk_view_render(v, &d, 0, 0, 48, 32);
    tk_view_last_damage(v, &dmg);
    TK_CHECKF(!dmg.empty && dmg.x == 0 && dmg.y == 0 && dmg.w == 48 && dmg.h == 32,
              "texture change damage must be full rect");
    tk_view_destroy(v);

    /* 7. Scroll control metric: 1-texel scroll at z = 1. The newly exposed zone is
     * exactly one column (geometric: |delta_offset| * zoom == 1 canvas px).
     * With an x-uniform texture fully covering the canvas before and after,
     * the pixel diff is empty, so any correct damage is an over-approximation
     * (core damage = bbox of placements, see README). */
    {
        tk_mask col; /* raw bytes reused as an A8 canvas: columns uniform */
        col.w = 64;
        col.h = 32;
        col.px = (unsigned char *)malloc((size_t)64 * 32);
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 64; x++)
                col.px[y * 64 + x] = (unsigned char)(40 + (y * 4) % 216);
        tk_canvas ctex = tk_mask_canvas(&col);
        v = tk_view_create();
        tk_view_set_texture(v, &ctex);
        tk_view_set_offset(v, 3.0, 3.0);
        tk_buf a = tk_buf_new(48, 32), b = tk_buf_new(48, 32);
        tk_canvas da = tk_buf_canvas(&a), db = tk_buf_canvas(&b);
        tk_view_render(v, &da, 0, 0, 48, 32);
        tk_view_set_offset(v, 4.0, 3.0);
        tk_view_render(v, &db, 0, 0, 48, 32);
        tk_view_last_damage(v, &dmg);
        tk_diff df = tk_diff_buf(&a, &b);
        TK_CHECKF(df.found == 0, "x-shift on x-uniform covering texture must not change pixels");
        TK_CHECKF(rect_contains(&dmg, &df), "damage must over-cover the empty diff");
        TK_CHECK(dmg.x >= 0 && dmg.y >= 0 && dmg.x + dmg.w <= 48 && dmg.y + dmg.h <= 32);
        /* the scroll metric itself: newly exposed zone = 1 canvas pixel */
        double ox, oy, zo;
        view_state(v, &ox, &oy, &zo);
        TK_CHECK(fabs((ox - 3.0) * zo) <= 1.0 + 1e-9);
        tk_buf_free(&a);
        tk_buf_free(&b);
        free(col.px);
        tk_view_destroy(v);
    }

    tk_buf_free(&c);
    tk_buf_free(&texb);
    tk_buf_free(&texb2);
}

/* ------------------------------------------------------- robustness */

static void test_robustness(void)
{
    /* NULL view everywhere */
    tk_view_destroy(NULL);
    TK_CHECK(tk_view_changed(NULL) == 0);
    tk_view_set_texture(NULL, NULL);
    tk_view_set_offset(NULL, 0, 0);
    tk_view_set_zoom(NULL, 1.0);
    tk_view_set_filter(NULL, TK_NEAREST);
    tk_view_zoom_at(NULL, 2.0, 0, 0);
    tk_view_set_zoom_range(NULL, 0, 0);
    tk_view_render(NULL, NULL, 0, 0, 10, 10);
    tk_view_render_ex(NULL, NULL, NULL, 0, 0, 10, 10);
    tk_view_last_damage(NULL, NULL);

    /* valid view, NULL/bad dst */
    tk_buf texb = tk_buf_gradient(8, 8);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_render(v, NULL, 0, 0, 10, 10);

    /* huge offsets and anchor values: finite math only, no UB */
    tk_buf c = tk_buf_new(32, 32);
    tk_canvas d = tk_buf_canvas(&c);
    tk_view_set_offset(v, 1e15, -1e15);
    tk_view_render(v, &d, 0, 0, 32, 32);
    tk_view_zoom_at(v, 2.0, 1e300, -1e300);
    tk_view_render(v, &d, 0, 0, 32, 32);
    tk_view_set_offset(v, 0, 0);
    tk_view_set_zoom(v, 1.0);
    tk_view_render(v, &d, 0, 0, 32, 32); /* must still draw normally */
    TK_CHECK(tk_view_changed(v) == 0);

    tk_view_destroy(v);
    tk_buf_free(&c);
    tk_buf_free(&texb);
}

/* ------------------------------------------------------- perf smoke */

static double now_sec(void)
{
    return (double)clock() / (double)CLOCKS_PER_SEC; /* CPU time, portable C99 */
}

static void test_perf_smoke(void)
{
    tk_buf texb = tk_buf_gradient(2000, 1000);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_buf c = tk_buf_new(2000, 1000);
    tk_canvas d = tk_buf_canvas(&c);

    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 10.3, 7.7);

    double t0 = now_sec();
    tk_view_render(v, &d, 0, 0, 2000, 1000);
    double t_near = now_sec() - t0;

    tk_view_set_filter(v, TK_BILINEAR);
    t0 = now_sec();
    tk_view_render(v, &d, 0, 0, 2000, 1000);
    double t_bil = now_sec() - t0;

    /* 200x50 cells at 10x20 px/cell is the same 2000x1000 canvas; also time
     * the raw 200x50 pixel viewport. */
    tk_view_set_filter(v, TK_NEAREST);
    t0 = now_sec();
    tk_view_render(v, &d, 0, 0, 200, 50);
    double t_small = now_sec() - t0;

    /* 1-texel scroll damage redraw zone (geometry, gradient tex). */
    tk_buf texb2 = tk_buf_gradient(64, 64);
    tk_canvas tex2 = tk_buf_canvas(&texb2);
    tk_view_set_texture(v, &tex2);
    tk_view_set_offset(v, 3.0, 3.0);
    tk_buf c2 = tk_buf_new(2000, 1000);
    tk_canvas d2 = tk_buf_canvas(&c2);
    tk_view_render(v, &d2, 0, 0, 2000, 1000);
    tk_view_set_offset(v, 4.0, 3.0);
    tk_view_render(v, &d2, 0, 0, 2000, 1000);
    tk_rect_t dmg;
    tk_view_last_damage(v, &dmg);

    printf("[perf] nearest 2000x1000 @z1: %.2f ms | bilinear: %.2f ms "
           "(x%.2f) | 200x50: %.3f ms | 1-texel scroll damage: %dx%d\n",
           t_near * 1e3, t_bil * 1e3, t_bil / t_near, t_small * 1e3,
           dmg.w, dmg.h);

    tk_view_destroy(v);
    tk_buf_free(&c);
    tk_buf_free(&c2);
    tk_buf_free(&texb);
    tk_buf_free(&texb2);
}

/* --------------------------------------- PNG encoder cross-validation */

static void test_png_validation(void)
{
    /* RGBA texture: PNG next to a raw pixel dump for the independent
     * python validator (CRC/adler/stored-blocks/pixels/determinism). */
    tk_buf texb = tk_buf_gradient(32, 24);
    tk_canvas tex = tk_buf_canvas(&texb);
    TK_CHECK(tk_png_write(tk_tmp_path("validate_rgba.png"), &tex) == 0);
    TK_CHECK(tk_png_write(tk_tmp_path("validate_rgba.png.again"), &tex) == 0);
    FILE *fp = fopen(tk_tmp_path("validate_rgba.rgba"), "wb");
    TK_CHECK(fp != NULL);
    fwrite(tex.pixels, 1, (size_t)tex.w * 4 * (size_t)tex.h, fp);
    fclose(fp);
    tk_buf_free(&texb);

    tk_mask m = tk_mask_new(16, 16);
    tk_canvas mtex = tk_mask_canvas(&m);
    TK_CHECK(tk_png_write(tk_tmp_path("validate_gray.png"), &mtex) == 0);
    TK_CHECK(tk_png_write(tk_tmp_path("validate_gray.png.again"), &mtex) == 0);
    fp = fopen(tk_tmp_path("validate_gray.gray"), "wb");
    TK_CHECK(fp != NULL);
    fwrite(m.px, 1, (size_t)m.w * (size_t)m.h, fp);
    fclose(fp);
    tk_mask_free(&m);
}

/* --------------------------------- reference oracle fuzz (nearest/bilinear) */

static unsigned lcg_state = 42;

static unsigned lcg(void)
{
    lcg_state = lcg_state * 1103515245u + 12345u;
    return lcg_state >> 8;
}

/* Independent naive per-pixel renderer: the definition of the sampling
 * conventions (texel = floor(u+0.5) for nearest, half-texel interior with
 * clamp-to-edge for bilinear) plus the same straight-alpha blend formulas.
 * The run-based core must produce identical bytes. */
static unsigned char mix_ref(unsigned s, unsigned d, unsigned a)
{
    unsigned v = s * a + d * (255u - a);
    v += 128u;
    v += v >> 8;
    return (unsigned char)(v >> 8);
}

static void blend_ref(unsigned char *p, unsigned r, unsigned g, unsigned b, unsigned a)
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
    p[0] = mix_ref(r, p[0], a);
    p[1] = mix_ref(g, p[1], a);
    p[2] = mix_ref(b, p[2], a);
    unsigned va = a * 255u + (unsigned)p[3] * (255u - a);
    va += 128u;
    va += va >> 8;
    p[3] = (unsigned char)(va >> 8);
}

static unsigned char to_byte_ref(double d)
{
    long c = lround(d);
    if (c < 0)
        c = 0;
    if (c > 255)
        c = 255;
    return (unsigned char)c;
}

static void fetch_texel(const tk_canvas *t, int tx, int ty, unsigned colr,
                        unsigned colg, unsigned colb,
                        unsigned *r, unsigned *g, unsigned *b, unsigned *a)
{
    const unsigned char *row = t->pixels + (size_t)ty * (size_t)t->stride;
    if (t->fmt == TK_FMT_RGBA8) {
        const unsigned char *p = row + (size_t)tx * 4;
        *r = p[0];
        *g = p[1];
        *b = p[2];
        *a = p[3];
    } else {
        *r = colr;
        *g = colg;
        *b = colb;
        *a = row[tx];
    }
}

static void render_ref(const tk_canvas *t, tk_filter_t filt,
                       unsigned colr, unsigned colg, unsigned colb,
                       double offx, double offy, double zoom, tk_buf *out)
{
    int tw = t->w, th = t->h;
    for (int y = 0; y < out->h; y++) {
        for (int x = 0; x < out->w; x++) {
            double ux = (double)x / zoom + offx;
            double uy = (double)y / zoom + offy;
            unsigned char *p = out->px + ((size_t)y * (size_t)out->w + (size_t)x) * 4;
            if (filt == TK_NEAREST) {
                long tx = (long)floor(ux + 0.5);
                long ty = (long)floor(uy + 0.5);
                if (tx >= 0 && tx < tw && ty >= 0 && ty < th) {
                    unsigned r, g, b, a;
                    fetch_texel(t, (int)tx, (int)ty, colr, colg, colb, &r, &g, &b, &a);
                    blend_ref(p, r, g, b, a);
                }
            } else {
                double nyd = floor(uy + 0.5);
                if (nyd < 0.0 || nyd >= (double)th)
                    continue;
                double nxd = floor(ux + 0.5);
                if (nxd < 0.0 || nxd >= (double)tw)
                    continue;
                double fy = uy - floor(uy);
                double fx = ux - floor(ux);
                long jx = (long)floor(ux);
                long jy = (long)floor(uy);
                int jx0 = (int)(jx < 0 ? 0 : jx);
                int jx1 = (int)(jx + 1 < tw ? jx + 1 : tw - 1);
                int jy0 = (int)(jy < 0 ? 0 : jy);
                int jy1 = (int)(jy + 1 < th ? jy + 1 : th - 1);
                unsigned r, g, b, a;
                if (t->fmt == TK_FMT_RGBA8) {
                    unsigned c00r, c00g, c00b, c00a, c10r, c10g, c10b, c10a;
                    unsigned c01r, c01g, c01b, c01a, c11r, c11g, c11b, c11a;
                    fetch_texel(t, jx0, jy0, colr, colg, colb, &c00r, &c00g, &c00b, &c00a);
                    fetch_texel(t, jx1, jy0, colr, colg, colb, &c10r, &c10g, &c10b, &c10a);
                    fetch_texel(t, jx0, jy1, colr, colg, colb, &c01r, &c01g, &c01b, &c01a);
                    fetch_texel(t, jx1, jy1, colr, colg, colb, &c11r, &c11g, &c11b, &c11a);
                    r = to_byte_ref((1.0 - fy) * ((1.0 - fx) * c00r + fx * c10r) +
                                    fy * ((1.0 - fx) * c01r + fx * c11r));
                    g = to_byte_ref((1.0 - fy) * ((1.0 - fx) * c00g + fx * c10g) +
                                    fy * ((1.0 - fx) * c01g + fx * c11g));
                    b = to_byte_ref((1.0 - fy) * ((1.0 - fx) * c00b + fx * c10b) +
                                    fy * ((1.0 - fx) * c01b + fx * c11b));
                    a = to_byte_ref((1.0 - fy) * ((1.0 - fx) * c00a + fx * c10a) +
                                    fy * ((1.0 - fx) * c01a + fx * c11a));
                } else {
                    unsigned m00, m10, m01, m11;
                    m00 = t->pixels[(size_t)jy0 * (size_t)t->stride + jx0];
                    m10 = t->pixels[(size_t)jy0 * (size_t)t->stride + jx1];
                    m01 = t->pixels[(size_t)jy1 * (size_t)t->stride + jx0];
                    m11 = t->pixels[(size_t)jy1 * (size_t)t->stride + jx1];
                    double m = (1.0 - fy) * ((1.0 - fx) * m00 + fx * m10) +
                               fy * ((1.0 - fx) * m01 + fx * m11);
                    r = colr;
                    g = colg;
                    b = colb;
                    a = to_byte_ref(m);
                }
                blend_ref(p, r, g, b, a);
            }
        }
    }
}

static void test_reference_oracle_fuzz(void)
{
    tk_buf texb = tk_buf_gradient(20, 15);
    tk_canvas tex = tk_buf_canvas(&texb);
    tk_mask mask = tk_mask_new(16, 16);
    tk_canvas mtex = tk_mask_canvas(&mask);

    for (int i = 0; i < 160; i++) {
        tk_filter_t filt = (lcg() & 1) ? TK_BILINEAR : TK_NEAREST;
        int a8 = (lcg() % 4) == 0;
        const tk_canvas *t = a8 ? &mtex : &tex;
        double zoom, offx, offy;
        switch (lcg() % 5) {
        case 0: zoom = 0.05 + (double)(lcg() % 200) / 1000.0; break; /* 0.05..0.25 */
        case 1: zoom = 0.3 + (double)(lcg() % 140) / 100.0; break;   /* 0.3..1.7 */
        case 2: zoom = 1.8 + (double)(lcg() % 320) / 100.0; break;   /* 1.8..5.0 */
        case 3: zoom = 1.0; break;
        default: zoom = 0.5 * (1 + (double)(lcg() % 10) / 4.0); break;
        }
        offx = ((double)(lcg() % 4000) - 2000.0) / 100.0; /* -20..20, 2 decimals */
        offy = ((double)(lcg() % 4000) - 2000.0) / 100.0;

        tk_buf got = tk_buf_new(24, 18);
        tk_buf want = tk_buf_new(24, 18);
        tk_buf_fill(&got, 12, 34, 56, 78);
        tk_buf_fill(&want, 12, 34, 56, 78);

        tk_canvas d = tk_buf_canvas(&got);
        tk_view *v = tk_view_create();
        tk_view_set_texture(v, t);
        tk_view_set_filter(v, filt);
        tk_view_set_offset(v, offx, offy);
        tk_view_set_zoom(v, zoom);
        if (a8) {
            tk_draw_opts_t opt;
            opt.r = 255;
            opt.g = 120;
            opt.b = 40;
            opt.track_damage = 1;
            tk_view_render_ex(v, &opt, &d, 0, 0, 24, 18);
        } else {
            tk_view_render(v, &d, 0, 0, 24, 18);
        }
        tk_view_destroy(v);

        render_ref(t, filt, 255, 120, 40, offx, offy, zoom, &want);
        TK_CHECKF(tk_buf_equal(&got, &want),
                  "oracle mismatch #%d: filt=%d a8=%d z=%.4f off=(%.2f,%.2f)",
                  i, (int)filt, a8, zoom, offx, offy);

        tk_buf_free(&got);
        tk_buf_free(&want);
    }

    tk_buf_free(&texb);
    tk_mask_free(&mask);
}

/* ---------------------------------------------------------------- main */

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--update") == 0)
        g_update = 1;

    test_goldens();
    test_coverage_untouched();
    test_clip_degenerate();
    test_placement();
    test_zoom_range();
    test_zoom_at_series();
    test_changed();
    test_damage();
    test_robustness();
    test_reference_oracle_fuzz();
    test_png_validation();
    test_perf_smoke();

    return tkv_summary("core");
}
