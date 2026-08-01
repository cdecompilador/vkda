#include "../base/base.h"
#include "../os/os.h"
#include "../render/render.h"
#ifdef VKDA_SW_R
#include "../render/sw_render.h"
#endif
#if defined(VKDA_WIN) && defined(VKDA_SW_R)
#include "../render/win32_render.h"
#endif
#include "../fnt/font.h"
#include "../draw/draw.h"
#include "vkda.h"

#include "../base/base.c"
#include "../os/os.c"
#include "../render/render.c"
#include "../fnt/font_data.gen.c"
#include "../fnt/font.c"
#ifdef VKDA_SW_R
#include "../render/sw_render.c"
#endif
#if defined(VKDA_WIN) && defined(VKDA_SW_R)
#include "../render/win32_render.c"
#endif
#include "../draw/draw.c"

root_function String8
app_build_title(Arena *arena, float dt)
{
	u32 dt_ms = (u32)(dt * 1000.f + 0.5f);
	u32 fps   = (dt > 0.f) ? (u32)(1.f / dt + 0.5f) : 0;
	return push_stringf(arena, "vkda | %u32fps | %u32ms", fps, dt_ms);
}

global_variable R_Handle g_test_img = {0};

root_function void
main_entry(char **argv, usize argc)
{
	(void)argv;
	(void)argc;

	dr_reset();

	/* Create and configure window for rendering */
	os_window_open(S("vkda"));
	Arena *render_arena = arena_alloc(.name = S("render"));
	fnt_cache_init(render_arena);
	r_target_dt = 1.f / 144.f;
	R_Handle r_window = r_window_equip(render_arena);

	/* Load test image */
	Temp_Arena texture_scratch = get_scratch();
	g_test_img = r_tex2d_load_from_file(texture_scratch.arena, S("data\\wall.jpg"));
	release_scratch(texture_scratch);

	/* Main loop */
	R_Frame *frame_in_flight = 0;
	char last_key_letter = 0;

	for (;;)
	{
		Temp_Arena event_scratch = get_scratch();
		OS_Event *events;
		u32 event_count;
		os_window_poll_events(event_scratch.arena, &events, &event_count);

		/* NOTE(yago.aispuro): [events] vive en [event_scratch], hay que consumirlos aqui: despues
		 * del release el puntero queda colgando */
		for (u32 event_index = 0; event_index < event_count; event_index++)
		{
			OS_Event *event = &events[event_index];
			if (event->kind == OS_Event_Kind_KeyPress &&
			    event->key >= OS_Key_A && event->key <= OS_Key_Z)
				last_key_letter = (char)('a' + (event->key - OS_Key_A));
		}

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

		dr_blur(rng2f(v2f(220, 200), v2f(480, 360)), rng2f(v2f(0, 0), v2f(1, 1)),
				g_test_img, 4.0f);

		{
		  f32 kappa = 0.5523f;
		  f32 cx = 620.f, cy = 440.f, r_out = 38.f, r_in = 20.f;
		  dr_stroke_style(v4f_0(), 0.f);
		  dr_begin_path();
		  dr_move_to(v2f(cx + r_out, cy));
		  dr_bezier_to(v2f(cx + r_out, cy + r_out*kappa), v2f(cx + r_out*kappa, cy + r_out), v2f(cx, cy + r_out));
		  dr_bezier_to(v2f(cx - r_out*kappa, cy + r_out), v2f(cx - r_out, cy + r_out*kappa), v2f(cx - r_out, cy));
		  dr_bezier_to(v2f(cx - r_out, cy - r_out*kappa), v2f(cx - r_out*kappa, cy - r_out), v2f(cx, cy - r_out));
		  dr_bezier_to(v2f(cx + r_out*kappa, cy - r_out), v2f(cx + r_out, cy - r_out*kappa), v2f(cx + r_out, cy));
		  dr_move_to(v2f(cx + r_in, cy));
		  dr_bezier_to(v2f(cx + r_in, cy - r_in*kappa), v2f(cx + r_in*kappa, cy - r_in), v2f(cx, cy - r_in));
		  dr_bezier_to(v2f(cx - r_in*kappa, cy - r_in), v2f(cx - r_in, cy - r_in*kappa), v2f(cx - r_in, cy));
		  dr_bezier_to(v2f(cx - r_in, cy + r_in*kappa), v2f(cx - r_in*kappa, cy + r_in), v2f(cx - r_in + r_in, cy + r_in));
		  dr_bezier_to(v2f(cx + r_in*kappa, cy + r_in), v2f(cx + r_in, cy + r_in*kappa), v2f(cx + r_in, cy));
		  dr_fill(v4f(1.f, 0.85f, 0.2f, 1.f));
		}

		{
		  f32 scx = 730.f, scy = 440.f, sr = 38.f;
		  f32 star_x[5] = { 0.f, 0.5878f, -0.9511f, 0.9511f, -0.5878f };
		  f32 star_y[5] = { -1.f, 0.8090f, -0.3090f, -0.3090f, 0.8090f };
		  dr_stroke_style(v4f_0(), 0.f);
		  dr_begin_path();
		  dr_move_to(v2f(scx + sr * star_x[0], scy + sr * star_y[0]));
		  for (u32 star_index = 1; star_index < 5; star_index++)
			dr_line_to(v2f(scx + sr * star_x[star_index], scy + sr * star_y[star_index]));
		  dr_close_path();
		  dr_fill(v4f(0.4f, 0.8f, 1.f, 1.f));
		}

		{
			Vec4F32 white = v4f(1.f, 1.f, 1.f, 1.f);
			Vec4F32 cyan  = v4f(0.2f, 0.9f, 1.f, 1.f);

			/* borde: grosor 1, 3 y 8, con esquina recta y con esquina redondeada */
			float border_thickness[3] = { 1.f, 3.f, 8.f };
			for (u32 border_index = 0; border_index < 3; border_index++)
			{
				f32 x = 20.f + (f32)border_index * 75.f;
				dr_rect2d(rng2f(v2f(x, 495.f), v2f(x + 60.f, 545.f)),
				          white, 0.f, border_thickness[border_index]);
				dr_rect2d(rng2f(v2f(x + 230.f, 495.f), v2f(x + 290.f, 545.f)),
				          cyan, 20.f, border_thickness[border_index]);
			}

			/* gradiente de 4 esquinas con radios independientes */
			Vec4F32 gradient_colors[4] = { v4f(1.f, 0.f, 0.f, 1.f), v4f(0.f, 1.f, 0.f, 1.f),
			                               v4f(0.f, 0.f, 1.f, 1.f), v4f(1.f, 1.f, 0.f, 1.f) };
			float gradient_radii[4] = { 0.f, 24.f, 24.f, 0.f };
			dr_rect2d_ex(rng2f(v2f(480.f, 495.f), v2f(600.f, 545.f)),
			             gradient_colors, gradient_radii, 0.f);

			/* xform anidado: la traslacion y la escala se componen */
			dr_transform2d(mat3x3f_translate(v2f(20.f, 240.f)))
			{
				dr_transform2d(mat3x3f_scale(v2f(1.5f, 1.5f)))
				{
					dr_rect2d(rng2f(v2f(0.f, 0.f), v2f(60.f, 30.f)), cyan, 8.f, 2.f);
					dr_text2d(v2f(70.f, 0.f), S("xform"), 16.f, white, v4f_0());
				}
			}

			/* transparencia sobre el contenido de debajo */
			dr_push_transparency(0.6f);
			dr_rect2d(rng2f(v2f(220.f, 240.f), v2f(340.f, 285.f)), white, 6.f, 0.f);
			dr_text2d(v2f(230.f, 245.f), S("alpha"), 20.f, cyan, v4f_0());
			dr_pop_transparency();

			/* ultima tecla a-z pulsada */
			if (last_key_letter != 0)
			{
				char key_text[2] = { last_key_letter, 0 };
				dr_text2d(v2f(725.f, 488.f), S(key_text), 48.f,
				          v4f(1.f, 0.15f, 0.15f, 1.f), v4f_0());
			}

			/* estrellita siguiendo al raton, crece y cambia de color al pulsar */
			OS_Input_State input = os_input_state();
			if (input.mouse_in_window)
			{
				f32 star_x[5] = { 0.f, 0.5878f, -0.9511f, 0.9511f, -0.5878f };
				f32 star_y[5] = { -1.f, 0.8090f, -0.3090f, -0.3090f, 0.8090f };
				b32 pressed   = input.mouse_button_mask != 0;
				f32 radius    = pressed ? 20.f : 13.f;
				Vec4F32 color = pressed ? v4f(1.f, 0.85f, 0.2f, 1.f)
				                        : v4f(1.f, 1.f, 1.f, 0.9f);

				dr_stroke_style(v4f_0(), 0.f);
				dr_begin_path();
				dr_move_to(v2f(input.mouse_position.x + radius * star_x[0],
				               input.mouse_position.y + radius * star_y[0]));
				for (u32 star_index = 1; star_index < 5; star_index++)
					dr_line_to(v2f(input.mouse_position.x + radius * star_x[star_index],
					               input.mouse_position.y + radius * star_y[star_index]));
				dr_close_path();
				dr_fill(color);
			}
		}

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

root_function void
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
