/* Golden test case table shared by the golden tests. */
#ifndef TKV_GOLDEN_CASES_H
#define TKV_GOLDEN_CASES_H

#include "util.h"

typedef struct {
    const char *name;
    tk_filter_t filter;
    double zoom, offx, offy;
    int fmt_a8; /* texture format: 0 = RGBA8, 1 = A8 */
    int clip;   /* 1 = render into the sub-rectangle (10,6,24,18) */
    int cw, ch; /* canvas size */
} tk_golden_case;

const tk_golden_case *tk_golden_cases(int *count);
void tk_golden_render(int index, tk_buf *out); /* fresh zeroed canvas, rendered */

#endif /* TKV_GOLDEN_CASES_H */
