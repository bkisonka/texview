# texview

Embedded texture viewer in pure C99, no external dependencies: renders a fragment of a pixel texture into a target canvas honoring scroll offset and zoom, and computes the damage region.

```
content source (md / mermaid / png / ...) → texture generator → texview(texture, offset, zoom) → backend
```

Roles are separated: content generators produce a pixel buffer (`tk_canvas`), the core performs the "texture + offset + zoom → canvas fragment" transform, and backends carry the result to the output medium (kitty graphics protocol, ANSI half-blocks, PNG file). N generators + 1 core + M backends instead of an N×M matrix.

*Readme на русском: [README.ru.md](README.ru.md)*

## Install

Prebuilt packages (Linux x86_64: static/shared libraries, headers and a fully static demo binary) are available on the [Releases](https://github.com/bkisonka/texview/releases/latest) page. Or build from source:

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build          # tests + independent PNG validation (needs python3)
```

Targets: `libtexview.a` / `libtexview.so` (core), `libtexview_png.a`, `libtexview_kitty.a`, `libtexview_ansi.a` (backends). Flags: `-std=c99 -Wall -Wextra -Werror -pedantic`. Sanitizers: `cmake -B build-san -DTK_SANITIZE=ON` (ASan+UBSan). Demo: `build/bin/gradient [kitty|ansi|png|all]`.

Using the core:

```c
tk_view *v = tk_view_create();
tk_view_set_texture(v, &tex);        /* tk_canvas is a non-owning descriptor */
tk_view_set_offset(v, 10.5, 6.25);   /* texture texels, double, no rounding */
tk_view_set_zoom(v, 2.0);            /* 1.0 = 1:1 */
tk_view_render(v, &dst, dx, dy, dw, dh);
tk_rect_t dmg;
tk_view_last_damage(v, &dmg);        /* what to redraw */
tk_view_destroy(v);
```

## Coordinate model

The canvas is a window into texture coordinates. A canvas pixel `(cx, cy)` inside the output rectangle `(dx, dy, dw, dh)` samples the texture point:

```
tx = (cx − dx) / zoom + offset_x        ty = (cy − dy) / zoom + offset_y
```

- Offsets are stored as `double`; negative and out-of-texture values are valid; the uncovered part of the canvas is **left untouched** (never zeroed).
- `tk_view_zoom_at(z, ax, ay)`: the texture point under the anchor `(ax, ay)` (in raw canvas coordinates, d = 0 convention) stays under the anchor after the zoom; the zoom is clamped to `[zmin, zmax]` first, then the offset is recomputed.
- Zoom `≤ 0` or non-finite in `set_zoom`/`zoom_at` is ignored; `0.0` on a range bound means "do not limit on that side".

## Conventions

**Formats.** `TK_FMT_RGBA8` (32 bits: R,G,B,A) and `TK_FMT_A8` (mask; the color comes from `tk_draw_opts_t`). All colors are straight alpha (not premultiplied): `dst = src·a + dst·(1−a)` for color channels, `dst_a = src_a + dst_a·(1−src_a)` for the alpha channel. Integer division by 255 uses exact rounding. Plain `render` uses black and `track_damage = 1` for A8 textures.

**Nearest.** Texel = `floor(u + 0.5)` where `u` comes from the model above. Rendering walks runs between half-texel interval boundaries `[t−0.5, t+0.5)` (not per-pixel rounding), which keeps column/row widths uniform at `z ≥ 1` regardless of the fractional offset — no jitter.

**Bilinear.** A pixel is inside the texture iff its nearest texel is inside (`u ∈ [−0.5, w−0.5)`); inside, indices are clamped to the edges (clamp-to-edge); outside, the pixel is transparent and the destination is left untouched. Minification aliases by design (mip-maps are out of scope).

**Damage.** Purely geometric, a superset of the actual change:
- view parameters (texture pointer, filter, A8 color, offset, zoom) and the output rectangle equal the previous render → empty;
- offset/zoom moved → bounding box of the union of both placements (+1 texel margin for bilinear) ∩ output rectangle ∩ canvas;
- texture/filter/color/output rectangle changed (or the previous render had `track_damage = 0`) → union of the output rectangles.

Design limitation: in-place mutation of texture memory under the same `tk_canvas` pointer is invisible to the core. Tests verify the oracle "pixel diff of two renders ⊆ damage".

**Kitty backend.** Pixel data is transmitted uncompressed (no `o` key), `f=32` RGBA / `f=24` RGB, chunks ≤ 4096 bytes of base64 (`m=1`, last chunk `m=0`, non-final chunks are multiples of 4). On texture change: `a=d,d=i,i=<old>` followed by a fresh `a=t` under a new id. Scroll/zoom is placement-only (`a=p`: `x,y,w,h` from `tk_placement_t`, `X,Y` — pixel offset inside the cell, `c,r` — cells, position via `ESC[<r>;<c>H` + `C=1`). Exactly one `a=t` per texture regardless of the number of scrolls is asserted by tests. A8 textures are expanded to RGBA using the configured mask color.

**ANSI backend.** One terminal cell carries two pixels: `U+2580` (`▀`), top pixel = fg (`SGR 38;2`), bottom = bg (`SGR 48;2`); bottom-only → `U+2584` (`▄`); a transparent half composites over black; an empty cell is a plain space; SGR is reset after every cell; rows are joined with `\n`. The image is `cols × 2·rows` pixels shaped `cell_w × cell_h/2`. When `cell_w ≠ cell_h/2` and `allow_distort = 0`, the visible window is adjusted to the true aspect (a slightly smaller fragment, centered on the view window); `allow_distort = 1` stretches as is.

**PNG backend.** RGBA8 → color type 6, A8 → color type 0 (grayscale), depth 8, no interlace, filter 0, zlib stored blocks (method 0) + adler32 + CRC32. The output is fully deterministic — golden files are byte-stable. It serves as the regression-test oracle and is additionally validated by an independent decoder (`tests/validate_png.py`: CRC, zlib/adler, stored blocks, pixels, determinism).

## Tests

```sh
ctest --test-dir build                       # run
./build/tests/test_core --update             # regenerate core golden PNGs
./build/tests/test_kitty --update            # regenerate kitty string goldens
./build/tests/test_ansi --update             # regenerate ansi string goldens
```

The core golden matrix: {nearest, bilinear} × {z = 1, 0.5, 2.5, 0.013} × {offsets (0,0), (3.5,−2.25), (−7,−9), fully outside} × {RGBA→RGBA, A8→RGBA, clipped}. Plus: the `zoom_at` series 1→2→1→4→0.5 with the anchor invariant, a damage oracle based on the pixel diff of two renders, clipping/degenerate cases, robustness (NULL, zero/negative sizes, huge offsets — under ASan+UBSan), and a reference-oracle fuzz: an independent naive per-pixel renderer must match the run-based core byte-for-byte across 160 randomized configurations.

## Performance control numbers (not a gate)

Release, `-O3`, gcc 13.3 (CPU time, gradient texture with a semi-transparent pattern):

| scenario | value |
|---|---|
| `render` nearest, 2000×1000 px (200×50 cells of 10×20) @ z=1 | ~40 ms |
| bilinear, same fragment | ~52 ms (**×1.28**, requirement ≤ ×3) |
| `render` nearest, 200×50 px @ z=1 | ~0.20 ms |
| 1-texel scroll @ z=1 | newly exposed zone = 1 column (`\|Δoff\|·zoom`); core damage = bbox of placements (see conventions above) |

The nearest inner loop is a linear run walk; `a == 0` runs are skipped, `a == 255` is a direct write.

## Layout

```
include/texview.h      public API (doxygen)
src/                   core: view.c, render.c, damage.c
backends/              texview_{png,kitty,ansi} — independent modules
tests/                 golden files, runners, independent PNG validator
examples/gradient.c    gradient + all three backends
```

## Out of scope

Image decoders, markdown/diagram engines, input events and animations, text rendering, X11/Wayland/SDL bindings, SIMD, and other pixel formats (the `fmt` field is reserved for growth).

## License

MIT — see [LICENSE](LICENSE).
