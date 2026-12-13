/* Kitty backend string-golden tests: fixture canvas + fixed cell,
 * compare escape output byte-for-byte with golden files.
 * Key assertion: exactly one a=t per texture regardless
 * of the number of scrolls/zooms.
 * Usage: test_kitty [--update]
 */
#include <stdio.h>
#include <string.h>

#include "util.h"
#include "texview_kitty.h"

static int g_update = 0;

static tk_kitty_cfg base_cfg(tk_cap *cap)
{
    tk_kitty_cfg cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.write_fn = tk_cap_write;
    cfg.ctx = cap;
    cfg.cell_w = 10;
    cfg.cell_h = 20;
    cfg.quiet = 1;
    return cfg;
}

static void scenario_basic(void)
{
    tk_cap cap = { 0 };
    tk_kitty_cfg cfg = base_cfg(&cap);
    cfg.chunk_bytes = 16; /* force multi-chunk on a small texture */

    tk_buf texb = tk_buf_gradient(6, 4);
    tk_canvas tex = tk_buf_canvas(&texb);

    tk_kitty *k = tk_kitty_create(&cfg);
    TK_CHECK(k != NULL);
    TK_CHECK(tk_kitty_set_texture(k, &tex) == 0);

    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    tk_view_set_offset(v, 1.5, 0.25);
    tk_view_set_zoom(v, 2.0);
    TK_CHECK(tk_kitty_present(k, v, 20, 40, 100, 60) == 0);

    TK_CHECKF(tk_cap_count(&cap, "a=t") == 1, "one transmit, got %u",
              tk_cap_count(&cap, "a=t"));
    TK_CHECK(tk_cap_count(&cap, "a=p") == 1);

    FILE *fp = fopen(tk_tmp_path("kitty_basic.txt"), "wb");
    TK_CHECK(fp != NULL);
    fwrite(cap.data, 1, cap.len, fp);
    fclose(fp);
    tk_golden_check("kitty_basic.txt", tk_tmp_path("kitty_basic.txt"), g_update);

    tk_kitty_destroy(k);
    tk_view_destroy(v);
    tk_buf_free(&texb);
    tk_cap_free(&cap);
}

static void scenario_scroll(void)
{
    tk_cap cap = { 0 };
    tk_kitty_cfg cfg = base_cfg(&cap); /* default chunk: single chunk */

    tk_buf texb = tk_buf_gradient(8, 6);
    tk_canvas tex = tk_buf_canvas(&texb);

    tk_kitty *k = tk_kitty_create(&cfg);
    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    TK_CHECK(tk_kitty_set_texture(k, &tex) == 0);

    /* 6 presents with varying offset/zoom: scroll and zoom WITHOUT retransmit */
    static const double seq[][3] = {
        { 0.0, 0.0, 1.0 }, { 1.0, 0.0, 1.0 }, { 1.0, 1.5, 1.0 },
        { 2.5, 1.5, 2.0 }, { 2.5, 1.5, 0.5 }, { 0.0, 0.0, 1.0 }
    };
    for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
        tk_view_set_offset(v, seq[i][0], seq[i][1]);
        tk_view_set_zoom(v, seq[i][2]);
        TK_CHECK(tk_kitty_present(k, v, 0, 0, 80, 60) == 0);
    }

    TK_CHECKF(tk_cap_count(&cap, "a=t") == 1,
              "scroll/zoom must not retransmit: a=t count = %u",
              tk_cap_count(&cap, "a=t"));
    TK_CHECKF(tk_cap_count(&cap, "a=p") == 6, "a=p count = %u",
              tk_cap_count(&cap, "a=p"));

    /* write capture to tmp and golden-check */
    FILE *fp = fopen(tk_tmp_path("kitty_scroll.txt"), "wb");
    TK_CHECK(fp != NULL);
    fwrite(cap.data, 1, cap.len, fp);
    fclose(fp);
    tk_golden_check("kitty_scroll.txt", tk_tmp_path("kitty_scroll.txt"), g_update);

    tk_kitty_destroy(k);
    tk_view_destroy(v);
    tk_buf_free(&texb);
    tk_cap_free(&cap);
}

static void scenario_texture_change(void)
{
    tk_cap cap = { 0 };
    tk_kitty_cfg cfg = base_cfg(&cap);

    tk_buf ta = tk_buf_gradient(6, 4);
    tk_buf tb = tk_buf_gradient(4, 4);
    tk_canvas ca = tk_buf_canvas(&ta);
    tk_canvas cb = tk_buf_canvas(&tb);

    tk_kitty *k = tk_kitty_create(&cfg);
    tk_view *v = tk_view_create();
    TK_CHECK(tk_kitty_set_texture(k, &ca) == 0);
    TK_CHECK(tk_kitty_present(k, v, 0, 0, 60, 40) == 0);
    TK_CHECK(tk_kitty_set_texture(k, &cb) == 0); /* delete old + transmit new */
    TK_CHECK(tk_kitty_present(k, v, 0, 0, 60, 40) == 0);
    TK_CHECK(tk_kitty_discard(k) == 0);

    TK_CHECKF(tk_cap_count(&cap, "a=t") == 2, "two transmits, got %u",
              tk_cap_count(&cap, "a=t"));
    TK_CHECKF(tk_cap_count(&cap, "a=d,d=i") == 2, "delete on change + discard: %u",
              tk_cap_count(&cap, "a=d,d=i"));

    FILE *fp = fopen(tk_tmp_path("kitty_change.txt"), "wb");
    TK_CHECK(fp != NULL);
    fwrite(cap.data, 1, cap.len, fp);
    fclose(fp);
    tk_golden_check("kitty_change.txt", tk_tmp_path("kitty_change.txt"), g_update);

    tk_kitty_destroy(k);
    tk_view_destroy(v);
    tk_buf_free(&ta);
    tk_buf_free(&tb);
    tk_cap_free(&cap);
}

static void scenario_rgb24_a8(void)
{
    tk_cap cap = { 0 };
    tk_kitty_cfg cfg = base_cfg(&cap);
    cfg.rgb24 = 1;
    cfg.quiet = 0;
    cfg.first_id = 7;
    cfg.mask_r = 255;
    cfg.mask_g = 120;
    cfg.mask_b = 40;

    tk_mask m = tk_mask_new(8, 6);
    tk_canvas tex = tk_mask_canvas(&m);

    tk_kitty *k = tk_kitty_create(&cfg);
    TK_CHECK(tk_kitty_set_texture(k, &tex) == 0);

    tk_view *v = tk_view_create();
    tk_view_set_texture(v, &tex);
    TK_CHECK(tk_kitty_present(k, v, 5, 10, 80, 40) == 0);

    /* A8 -> f=32 (mask color); now swap to an RGBA source: delete + f=24 */
    tk_buf g = tk_buf_gradient(4, 3);
    tk_canvas gtex = tk_buf_canvas(&g);
    TK_CHECK(tk_kitty_set_texture(k, &gtex) == 0);
    TK_CHECK(tk_kitty_present(k, v, 5, 10, 80, 40) == 0);
    tk_buf_free(&g);

    FILE *fp = fopen(tk_tmp_path("kitty_rgb24_a8.txt"), "wb");
    TK_CHECK(fp != NULL);
    fwrite(cap.data, 1, cap.len, fp);
    fclose(fp);
    tk_golden_check("kitty_rgb24_a8.txt", tk_tmp_path("kitty_rgb24_a8.txt"), g_update);

    tk_kitty_destroy(k);
    tk_view_destroy(v);
    tk_mask_free(&m);
    tk_cap_free(&cap);
}

static void scenario_repeat_noop(void)
{
    tk_cap cap = { 0 };
    tk_kitty_cfg cfg = base_cfg(&cap);
    tk_buf ta = tk_buf_gradient(6, 4);
    tk_canvas ca = tk_buf_canvas(&ta);
    tk_kitty *k = tk_kitty_create(&cfg);
    TK_CHECK(tk_kitty_set_texture(k, &ca) == 0);
    unsigned after_first = tk_cap_count(&cap, "a=t");
    TK_CHECK(tk_kitty_set_texture(k, &ca) == 0); /* same pointer: no-op */
    TK_CHECK(tk_cap_count(&cap, "a=t") == after_first);
    TK_CHECK(tk_kitty_present(k, NULL, 0, 0, 10, 10) == 0); /* NULL view: no-op */
    TK_CHECK(tk_kitty_present(k, NULL, 0, 0, 0, 0) == 0);
    TK_CHECK(tk_cap_count(&cap, "a=p") == 0);
    /* robustness */
    TK_CHECK(tk_kitty_set_texture(k, NULL) == -1);
    TK_CHECK(tk_kitty_set_texture(NULL, &ca) == -1);
    tk_kitty_destroy(NULL); /* NULL tolerated */
    tk_kitty_destroy(k);
    tk_cap_free(&cap);
    tk_buf_free(&ta);
}

int main(int argc, char **argv)
{
    if (argc > 1 && strcmp(argv[1], "--update") == 0)
        g_update = 1;

    scenario_basic();
    scenario_scroll();
    scenario_texture_change();
    scenario_rgb24_a8();
    scenario_repeat_noop();

    return tkv_summary("kitty");
}
