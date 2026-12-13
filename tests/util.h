/* Test utilities: tiny framework, fixtures, PNG golden helpers, capture. */
#ifndef TKV_TEST_UTIL_H
#define TKV_TEST_UTIL_H

#include <stddef.h>

#include "texview.h"

/* --- tiny test framework --- */
extern int tkv_check_count;
extern int tkv_fail_count;
void tkv_fail_at(const char *file, int line, const char *fmt, ...);
int  tkv_summary(const char *suite); /* prints result, returns number of failures */

#define TK_CHECK(cond)                                                      \
    do {                                                                    \
        tkv_check_count++;                                                  \
        if (!(cond))                                                        \
            tkv_fail_at(__FILE__, __LINE__, #cond);                         \
    } while (0)

#define TK_CHECKF(cond, ...)                                                \
    do {                                                                    \
        tkv_check_count++;                                                  \
        if (!(cond))                                                        \
            tkv_fail_at(__FILE__, __LINE__, __VA_ARGS__);                   \
    } while (0)

/* --- RGBA8 test buffer (stride == w*4) --- */
typedef struct {
    unsigned char *px;
    int w, h;
} tk_buf;

tk_buf        tk_buf_new(int w, int h);    /* zeroed */
void          tk_buf_free(tk_buf *b);
tk_canvas     tk_buf_canvas(const tk_buf *b);
void          tk_buf_fill(tk_buf *b, unsigned r, unsigned g, unsigned bl, unsigned a);
int           tk_buf_equal(const tk_buf *a, const tk_buf *b);
unsigned char tk_buf_at(const tk_buf *b, int x, int y, int channel);

/* --- fixtures --- */
tk_buf tk_buf_gradient(int w, int h); /* RGBA fixture with semi-transparent pattern */

typedef struct {
    unsigned char *px;
    int w, h;
} tk_mask;
tk_mask   tk_mask_new(int w, int h); /* A8 glyph-ish fixture (disc) */
void      tk_mask_free(tk_mask *m);
tk_canvas tk_mask_canvas(const tk_mask *m);

/* --- files --- */
int  tk_file_equal(const char *a, const char *b);
void tk_file_copy(const char *src, const char *dst);

/* --- golden helpers (TKV_GOLDEN_DIR / TKV_TMP_DIR from compile defs) --- */
const char *tk_golden_path(const char *name);      /* <GOLDEN_DIR>/<name> */
const char *tk_tmp_path(const char *name);         /* <TMP_DIR>/<name> */
void tk_golden_check(const char *name, const char *produced, int update);

/* --- capture buffer for write_fn-style backends --- */
typedef struct {
    unsigned char *data;
    size_t len, cap;
} tk_cap;

int  tk_cap_write(void *ctx, const char *buf, size_t len);
void tk_cap_free(tk_cap *c);
void tk_cap_clear(tk_cap *c);
unsigned tk_cap_count(const tk_cap *c, const char *needle); /* substring count */

/* --- pixel diff (damage oracle) --- */
typedef struct {
    int found;
    int x0, y0, x1, y1; /* half-open bbox of differing pixels */
} tk_diff;

tk_diff tk_diff_buf(const tk_buf *a, const tk_buf *b);

#endif /* TKV_TEST_UTIL_H */
