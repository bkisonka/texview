/* texview core: viewer state, view transform, geometry queries. */
#include <math.h>
#include <stdlib.h>

#include "internal.h"

tk_view *tk_view_create(void)
{
    tk_view *v = (tk_view *)calloc(1, sizeof(*v));
    if (!v)
        return NULL;
    v->zoom = 1.0;
    v->filter = TK_NEAREST;
    v->zmin = 0.0;
    v->zmax = 0.0;
    v->tex = NULL;
    v->damage.empty = 1;
    return v;
}

void tk_view_destroy(tk_view *v)
{
    free(v); /* texture memory is owned by the caller, never freed here */
}

static double clamp_zoom(const tk_view *v, double z)
{
    if (v->zmin > 0.0 && z < v->zmin)
        z = v->zmin;
    if (v->zmax > 0.0 && z > v->zmax)
        z = v->zmax;
    return z;
}

void tk_view_set_texture(tk_view *v, const tk_canvas *tex)
{
    if (!v)
        return;
    v->tex = tex;
    v->dirty = 1;
}

void tk_view_set_offset(tk_view *v, double x, double y)
{
    if (!v)
        return;
    v->off_x = x;
    v->off_y = y;
    v->dirty = 1;
}

void tk_view_set_zoom(tk_view *v, double z)
{
    if (!v || !(z > 0.0) || !isfinite(z))
        return;
    z = clamp_zoom(v, z);
    if (!(z > 0.0))
        return;
    v->zoom = z;
    v->dirty = 1;
}

void tk_view_set_filter(tk_view *v, tk_filter_t f)
{
    if (!v)
        return;
    if (f != TK_NEAREST && f != TK_BILINEAR)
        return;
    v->filter = f;
    v->dirty = 1;
}

void tk_view_zoom_at(tk_view *v, double z, double anchor_x, double anchor_y)
{
    if (!v || !(z > 0.0) || !isfinite(z))
        return;
    /* Clamp first: the anchor invariant must hold for the effective zoom. */
    z = clamp_zoom(v, z);
    if (!(z > 0.0))
        return;
    if (z != v->zoom) {
        /* Texture point under the anchor: t = anchor/z_old + off.
         * Keep it there: off_new = t - anchor/z_new. */
        v->off_x += anchor_x / v->zoom - anchor_x / z;
        v->off_y += anchor_y / v->zoom - anchor_y / z;
        v->zoom = z;
    }
    v->dirty = 1;
}

void tk_view_set_zoom_range(tk_view *v, double zmin, double zmax)
{
    if (!v)
        return;
    v->zmin = zmin;
    v->zmax = zmax;
    /* Re-clamp the current zoom into the new range. */
    v->zoom = clamp_zoom(v, v->zoom);
    v->dirty = 1;
}

void tk_view_placement(const tk_view *v, int cw, int ch, tk_placement_t *out)
{
    if (!out)
        return;
    if (!v) {
        out->px = 0.0;
        out->py = 0.0;
        out->pw = 0.0;
        out->ph = 0.0;
        return;
    }
    out->px = v->off_x;
    out->py = v->off_y;
    out->pw = (cw > 0) ? (double)cw / v->zoom : 0.0;
    out->ph = (ch > 0) ? (double)ch / v->zoom : 0.0;
}

void tk_view_last_damage(const tk_view *v, tk_rect_t *out)
{
    if (!out)
        return;
    if (!v) {
        out->x = 0;
        out->y = 0;
        out->w = 0;
        out->h = 0;
        out->empty = 1;
        return;
    }
    *out = v->damage;
}

int tk_view_changed(const tk_view *v)
{
    return v ? v->dirty : 0;
}
