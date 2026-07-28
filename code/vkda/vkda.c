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
#include "../draw/draw.c"

func String8
app_build_title(Arena *arena, float dt)
{
	u32 dt_ms = (u32)(dt * 1000.f + 0.5f);
	u32 fps   = (dt > 0.f) ? (u32)(1.f / dt + 0.5f) : 0;
	return push_stringf(arena, "vkda | %u32fps | %u32ms", fps, dt_ms);
}

global_variable R_Handle g_test_img = {0};

func void
main_entry(char **argv, usize argc)
{
	(void)argv;
	(void)argc;

	dr_reset();

	/* Create and configure window for rendering */
	os_window_open(S("vkda"));
	Arena render_arena = init_big_arena();
	fnt_cache_init(&render_arena);
	r_target_dt = 1.f / 60.f;
	R_Handle r_window = r_window_equip(&render_arena);

	/* Load test image */
	Temp_Arena texture_scratch = get_scratch();
	g_test_img = r_tex2d_load_from_file(texture_scratch.arena, S("data\\wall.jpg"));
	release_scratch(texture_scratch);

	/* Main loop */
	R_Frame *frame_in_flight = 0;

	for (;;)
	{
		Temp_Arena event_scratch = get_scratch();
		OS_Event *events;
		u32 event_count;
		os_window_poll_events(event_scratch.arena, &events, &event_count);
		release_scratch(event_scratch);

		if (os_window_should_close())
			break;

		if (frame_in_flight != 0)
		{
			DR_Event render_event = {0};
			if (!dr_pop_event(&render_event))
			{
				os_sleep_ms(1);
				continue;
			}
			r_window_present_frame(r_window, render_event.frame);
			frame_in_flight = 0;
		}

		r_begin_frame();
		Arena *frame_arena = r_frame_arena();

		DR_Bucket *bucket = dr_bucket_make(frame_arena);
		dr_bucket_push(bucket);

		f32 text_y = 10.f;
		u32 font_sizes[] = { 12, 16, 20, 24, 32 };
		for (u32 font_size_index = 0; font_size_index < carray_size(font_sizes); font_size_index++)
		{
			f32 font_size = (f32)font_sizes[font_size_index];
			dr_text2d(v2f(10.f, text_y), S("vkda 0123456789 ABCDEfghij"),
			          font_size, v4f(1.f, 1.f, 1.f, 1.f), v4f_0());
			text_y += font_size + 8.f;
		}

		dr_rect2d(rng2f(v2f(20,  400), v2f(180, 480)), v4f(1.f, 0.2f, 0.2f, 1.f), 20.f, 0.f);
		dr_rect2d(rng2f(v2f(200, 400), v2f(360, 480)), v4f(0.2f, 1.f, 0.2f, 1.f), 10.f, 0.f);
		dr_rect2d(rng2f(v2f(380, 400), v2f(540, 480)), v4f(0.2f, 0.2f, 1.f, 1.f),  5.f, 0.f);

		dr_img2d(rng2f(v2f(500, 20), v2f(760, 180)), rng2f(v2f(0, 0), v2f(1, 1)),
		         g_test_img, v4f(1.f, 1.f, 1.f, 1.f), 0.f);

		dr_push_tex_sample_kind(R_TexSampleKind_Linear);
		dr_img2d(rng2f(v2f(500, 200), v2f(760, 360)), rng2f(v2f(0, 0), v2f(1, 1)),
		         g_test_img, v4f(1.f, 0.4f, 0.4f, 1.f), 0.f);
		dr_pop_tex_sample_kind();

		dr_bucket_pop();

		r_window_submit(r_window, &bucket->passes);
		R_Frame *frame = r_end_frame();

		r_window_resize_target(r_window, frame);
		os_window_set_title(app_build_title(frame_arena, r_dt));

		if (dr_submit_frame(frame))
			frame_in_flight = frame;
	}

	dr_submit_quit();
}

func void
detached_entry(void)
{
	dr_reset();

	for (;;)
	{
		if (!dr_tick())
			break;
	}
}

#ifdef VKDA_WIN
#include "win32_vkda.c"
#endif
