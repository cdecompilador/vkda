# Vulkan Drawing App (it doesn't have vulkan yet)

## Modules

- **`base/base.c`** — Base types (u8–u64, i8–i64, f32, f64, b32, usize), arenas (big/scratch), lane/thread system, strings, math types (Vec2/Vec4/Rng2/Mat4x4), memory utilities (mem_copy/zero/clear), xxHash-based Set, utility macros (push_struct, push_array, get_scratch, assert, func).
- **`os/os.c`** — Cross-platform OS interface + Win32 implementation: virtual memory (reserve/commit/release), windowing, events, timing, console I/O, file I/O, thread barriers.
- **`render/render.c`** — Render API (`r_` prefix) and draw-command recording (`dr_` prefix): gizmo instances (rect, line, conic, bezier, spline, glyph), batches, passes, frame management. Includes backend via `#ifdef VKDA_SW_R`.
- **`render/sw_render.c`** — Software rasterizer: pixel blending, rect rasterization, conic (ellipse) rasterization, Bezier cubic with Wu anti-aliasing, spline (fill scanline + stroke Wu line), glyph atlas rasterization, glyph cache blit.
- **`render/win32_render.c`** — Win32 GDI blit layer: window equipment (HDC/pixel buffer), resize handling, `StretchDIBits`.
- **`fnt/font.c`** — Glyph cache module: 2-bytes-per-pixel atlas (byte 0=fill coverage, byte 1=stroke coverage), shelf-packing allocator, lock-free bucket list (CAS prepend), spinlock for atlas alloc.
- **`vkda/vkda.c`** — Unity build root and app logic: includes all modules in order, defines `fnt_draw_glyph`, main loop in `startup()`.
- **`vkda/win32_vkda.c`** — Win32 entry point: spawns worker threads, initializes barrier and broadcast memory.
- **`fnt/font_data.gen.c`**, **`render/comic_sans_font.gen.c`** — Generated glyph data. Do not edit.
- **`code/fwd.h`** — Auto-generated forward declarations by `fwd.exe`. Do not edit.
