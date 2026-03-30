#include <stdint.h>
#include <math.h>
#ifdef VKDA_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   i8;
typedef int16_t  i16;
typedef int32_t  i32;
typedef int64_t  i64;
typedef size_t   usize;
typedef u32      b32;
typedef float    f32;
typedef double   f64;

#include "../fwd.h"

#include "../base/base.c"
#include "../os/os.c"
#include "../render/render.c"

func void
fnt_draw_glyph(Arena *frame_arena, u32 codepoint, f32 font_size,
               f32 x, f32 y, Vec4F32 cont_color, Vec4F32 fill_color, f32 *advance)
{
	u32 glyph_idx = codepoint - FONT_GLYPH_ASCII_START;
	if (glyph_idx >= FONT_GLYPH_COUNT) return;

	struct FontGlyph *g = &g_font_glyphs[glyph_idx];
	*advance = g->advance_width * font_size;
	if (g->first == 0) return;

	R_GizmoInst *inst = _dr_gizmo_push(frame_arena);
	inst->kind              = R_GizmoKind_Glyph;
	inst->p0                = v2f(x, y);
	inst->color             = cont_color;
	inst->fill_color        = fill_color;
	inst->glyph.codepoint   = codepoint;
	inst->glyph.font_size   = font_size;
	inst->glyph.font_id     = 0;
	inst->bounds            = rng2f(v2f(x, y), v2f(x + g->advance_width * font_size, y + font_size));
}

func String8
_app_build_title(Arena *arena, float dt)
{
	u32 dt_ms = (u32)(dt * 1000.f + 0.5f);
	u32 fps   = (dt > 0.f) ? (u32)(1.f / dt + 0.5f) : 0;
	return push_stringf(arena, "Vulkan Drawing App | %u32fps | %u32ms", fps, dt_ms);
}


func void
startup(char **argv, usize argc)
{
	(void)argv;
	(void)argc;

	Arena render_arena = {0};
	R_Handle window_equip = {0};
	Arena fuzz_arena = {0};
	struct Xorshift32 rng = {0};
	static R_Handle g_test_img = {0};

	if (lane_index() == 0)
	{
		os_window_open(S("Vulkan Drawing App"));
		render_arena = init_big_arena();
		r_init(&render_arena);
		fnt_cache_init(&render_arena);
		r_target_dt = 1.f / 60.f;
		window_equip = r_window_equip(&render_arena);
		fuzz_arena = init_big_arena();
		rng.state = 0xDEADBEEF;

		// Load test image
		{
			Temp_Arena scratch = get_scratch();
			g_test_img = r_tex2d_load_from_file(scratch.arena, S("data\\wall.jpg"));
			release_scratch(scratch);
		}
	}
	lane_sync_ptr(&render_arena, 0);
	lane_sync_ptr(&window_equip, 0);

	b32 should_close = 0;
	while (1)
	{
		R_Frame *frame = 0;

		if (lane_index() == 0)
		{
			should_close = os_window_should_close();
			if (!should_close)
			{
				r_begin_frame();

				Arena *fa = r_frame_arena();
				OS_Event *events;
				u32 event_count;
				os_window_poll_events(fa, &events, &event_count);
				should_close = os_window_should_close();
			}
			if (!should_close)
			{
				Arena *fa = r_frame_arena();
				arena_clear(&fuzz_arena);
				DR_Bucket *fuzz_bucket = dr_bucket_make(&fuzz_arena);
				dr_bucket_set(fuzz_bucket);

				{
					f32 adv;
					f32 x = 10.f;
					f32 y = 10.f;

					u32 sizes[] = { 12, 16, 20, 24, 32, 40, 48 };
					for (u32 size_idx = 0; size_idx < 7; size_idx++)
					{
						f32 size = (f32)sizes[size_idx];
						x = 10.f;

						for (char c = 33; c < 127; c++)
						{
							Vec4F32 fill = v4f(1.f, 1.f, 1.f, 1.f);
							Vec4F32 cont = v4f(0.f, 0.f, 0.f, 0.f);
							r_draw_char(&fuzz_arena, c, size, x, y, cont, fill, &adv);
							x += adv + 2.f;

							if (x > 1150.f)
							{
								y += size + 8.f;
								x = 10.f;
							}
						}
						y += size + 16.f;
					}
				}

				/* Test rounded rects */
				dr_rect(fa, rng2f(v2f(50, 400), v2f(250, 500)), v4f(1.f, 0.2f, 0.2f, 1.f), 20.f, 0.f);
				dr_rect(fa, rng2f(v2f(300, 400), v2f(500, 500)), v4f(0.2f, 1.f, 0.2f, 1.f), 10.f, 0.f);
				dr_rect(fa, rng2f(v2f(550, 400), v2f(750, 500)), v4f(0.2f, 0.2f, 1.f, 1.f), 5.f, 0.f);

				// Image example A: full image, nearest sampling
				dr_img(fa, rng2f(v2f(800, 0), v2f(1100, 200)),
					   rng2f(v2f(0, 0), v2f(1, 1)),
					   g_test_img, v4f(1,1,1,1), 0.f);

				// Image example B: same image, bilinear, red tint
				dr_push_tex_sample_kind(R_TexSampleKind_Linear);
				dr_img(fa, rng2f(v2f(800, 210), v2f(1100, 410)),
					   rng2f(v2f(0, 0), v2f(1, 1)),
					   g_test_img, v4f(1.f, 0.4f, 0.4f, 1.f), 0.f);
				dr_pop_tex_sample_kind();

			r_window_submit(window_equip, dr_pass_list(fuzz_bucket));
				frame = r_end_frame();

				String8 title = _app_build_title(fa, r_dt);
				os_window_set_title(title);
			}
		}

		lane_sync_ptr(&frame, 0);
		if (frame != 0)
			r_window_present_frame(window_equip, frame);

		lane_sync_ptr(&should_close, 0);
		if (should_close) break;

	}
}

#ifdef VKDA_WIN
#include "win32_vkda.c"
#endif
