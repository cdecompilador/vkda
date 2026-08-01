#include "win32_render.h"

root_function R_Handle
r_window_equip(Arena *arena)
{
	Win32_R_SW_Window *win = push_struct(arena, Win32_R_SW_Window);
	HWND hwnd = os_window_get_handle()->hwnd;
	win->hdc = GetDC(hwnd);

	for (u32 i = 0; i < R_FRAME_COUNT; i++)
		r_frame_pool[i].arena = arena_alloc(.name = S("r_frame"));
	for (u32 i = 0; i < R_FRAME_COUNT; i++)
	{
		r_frame_pool[i].target.pixels_reserved = mb(64);
		r_frame_pool[i].target.pixels = (u32 *)os_mem_reserve(0, mb(64));
	}

	/* NOTE(yago.aispuro): los buffers de blur son globales y no por frame porque dr_tick garantiza
	 * que solo se rasteriza un frame a la vez; los scratch arenas no valen aqui (4mb, NoChain, y
	 * con afinidad de lane) */
	g_r_sw_blur_buffer_reserved  = mb(64);
	g_r_sw_blur_buffer_a         = (u8 *)os_mem_reserve(0, g_r_sw_blur_buffer_reserved);
	g_r_sw_blur_buffer_b         = (u8 *)os_mem_reserve(0, g_r_sw_blur_buffer_reserved);
	g_r_sw_blur_buffer_committed = 0;

	R_Handle h = {0};
	h.v = (u64)(usize)win;
	return h;
}

root_function void
r_window_unequip(R_Handle window)
{
	(void)window;
	for (u32 i = 0; i < R_FRAME_COUNT; i++)
		os_mem_release(r_frame_pool[i].target.pixels, r_frame_pool[i].target.pixels_reserved);
	os_mem_release(g_r_sw_blur_buffer_a, g_r_sw_blur_buffer_reserved);
	os_mem_release(g_r_sw_blur_buffer_b, g_r_sw_blur_buffer_reserved);
}

root_function void
r_window_resize_target(R_Handle window, R_Frame *frame)
{
	(void)window;
	R_SW_Window *target = &frame->target;

	HWND hwnd = os_window_get_handle()->hwnd;
	RECT client_rect;
	GetClientRect(hwnd, &client_rect);
	u32 width  = (u32)(client_rect.right - client_rect.left);
	u32 height = (u32)(client_rect.bottom - client_rect.top);
	if (width == target->width && height == target->height) return;
	if (width == 0 || height == 0) return;

	usize new_size = (usize)width * height * sizeof(u32);
	if (new_size > target->pixels_reserved)
	{
		os_mem_release(target->pixels, target->pixels_reserved);
		target->pixels_reserved = new_size * 2;
		target->pixels = (u32 *)os_mem_reserve(0, target->pixels_reserved);
	}
	os_mem_commit(target->pixels, new_size);
	target->width  = width;
	target->height = height;

	/* NOTE(yago.aispuro): el buffer de blur nunca supera el viewport, mas el margen del stride
	 * alineado a r_sw_blur_column_block */
	usize blur_size = (usize)(width + r_sw_blur_column_block) * height * sizeof(u32);
	if (blur_size > g_r_sw_blur_buffer_committed)
	{
		os_mem_commit(g_r_sw_blur_buffer_a, blur_size);
		os_mem_commit(g_r_sw_blur_buffer_b, blur_size);
		g_r_sw_blur_buffer_committed = blur_size;
	}
}

internal_function void
_r_sw_blit(Win32_R_SW_Window *win, R_SW_Window *target)
{
	BITMAPINFO bmi = {0};
	bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
	bmi.bmiHeader.biWidth       = (LONG)target->width;
	bmi.bmiHeader.biHeight      = -(LONG)target->height;
	bmi.bmiHeader.biPlanes      = 1;
	bmi.bmiHeader.biBitCount    = 32;
	bmi.bmiHeader.biCompression = BI_RGB;
	StretchDIBits(win->hdc,
		0, 0, (int)target->width, (int)target->height,
		0, 0, (int)target->width, (int)target->height,
		target->pixels, &bmi, DIB_RGB_COLORS, SRCCOPY);
}

root_function void
r_frame_rasterize(R_Frame *frame)
{
	R_SW_Window *target = &frame->target;
	R_PassList *passes = frame->passes;

	if (target->width == 0 || target->height == 0 || passes == 0)
		return;

	/* Find the divisor pair of lane_count() producing the most square cells */
	usize lc = (usize)lane_count();
	usize grid_cols = 1;
	{
		float best = 1e9f;
		for (usize c = 1; c <= lc; c++)
		{
			if (lc % c != 0) continue;
			usize r = lc / c;
			float cw = (float)target->width  / (float)c;
			float ch = (float)target->height / (float)r;
			float ratio = cw > ch ? cw / ch : ch / cw;
			if (ratio < best) { best = ratio; grid_cols = c; }
		}
	}
	usize grid_rows = lc / grid_cols;

	/* Per-lane cell bounds using fair distribution (same rounding as lane_range) */
	usize col = (usize)lane_index() % grid_cols;
	usize row = (usize)lane_index() / grid_cols;

	usize xvpl = target->width  / grid_cols, xleft = target->width  % grid_cols;
	usize yvpl = target->height / grid_rows, yleft = target->height % grid_rows;

	usize x_start = xvpl * col + (col < xleft ? col : xleft);
	usize x_end   = x_start + xvpl + (col < xleft ? 1 : 0);
	usize y_start = yvpl * row + (row < yleft ? row : yleft);
	usize y_end   = y_start + yvpl + (row < yleft ? 1 : 0);

	Rng2F32 lane_clip = rng2f(v2f((float)x_start, (float)y_start),
	                                  v2f((float)x_end,   (float)y_end));

	for (usize y = y_start; y < y_end; y++)
	{
		u32 *row_ptr = target->pixels + y * target->width;
		for (usize x = x_start; x < x_end; x++)
			row_ptr[x] = 0x1E1E1E;
	}

	lane_sync();

	for (R_PassNode *pass_node = passes->first; pass_node != 0; pass_node = pass_node->next)
	{
		R_Pass *pass = &pass_node->val;

		if (pass->kind == R_PassKind_Blur)
		{
			_r_sw_rasterize_blur(target, pass->params_blur, lane_clip, pass->blend_mode);
			continue;
		}

		R_BatchGroup2DList *groups = 0;
		if (pass->kind == R_PassKind_UI)    groups = &pass->params_ui->groups;
		if (pass->kind == R_PassKind_Gizmo) groups = &pass->params_gizmo->groups;
		if (groups == 0) continue;

		for (R_BatchGroup2DNode *group = groups->first; group != 0; group = group->next)
		{
			Rng2F32 gc = group->params.clip;
			Rng2F32 clip;
			clip.min.x = gc.min.x > lane_clip.min.x ? gc.min.x : lane_clip.min.x;
			clip.min.y = gc.min.y > lane_clip.min.y ? gc.min.y : lane_clip.min.y;
			clip.max.x = gc.max.x < lane_clip.max.x ? gc.max.x : lane_clip.max.x;
			clip.max.y = gc.max.y < lane_clip.max.y ? gc.max.y : lane_clip.max.y;

			R_BatchList *batches = &group->batches;
			for (R_BatchNode *batch = batches->first; batch != 0; batch = batch->next)
			{
				usize inst_size = batches->bytes_per_inst;
				usize inst_count = batch->val.byte_count / inst_size;
				for (usize i = 0; i < inst_count; i++)
				{
					void *inst_ptr = batch->val.v + i * inst_size;
					if (pass->kind == R_PassKind_UI)
						_r_sw_rasterize_rect(target, (R_Rect2DInst *)inst_ptr, &group->params, clip, pass->blend_mode);
					else
						_r_sw_rasterize_gizmo(target, (R_GizmoInst *)inst_ptr, &group->params, clip, pass->blend_mode);
				}
			}
		}
	}

	lane_sync();

#ifdef DEBUG
	if (lane_index() == 0)
	{
		Rng2F32 full_clip = rng2f(v2f(0, 0), v2f((float)target->width, (float)target->height));
		R_GizmoInst line  = {0};
		line.kind      = R_GizmoKind_Line;
		line.color     = v4f(1.f, 0.f, 0.f, 1.f);
		line.thickness = 0.f;

		for (usize c = 1; c < grid_cols; c++)
		{
			usize bx = xvpl * c + (c < xleft ? c : xleft);
			line.p0 = v2f((float)bx, 0.f);
			line.p1 = v2f((float)bx, (float)target->height - 1.f);
			_r_sw_rasterize_gizmo(target, &line, 0, full_clip, R_BlendMode_None);
		}
		for (usize r = 1; r < grid_rows; r++)
		{
			usize by = yvpl * r + (r < yleft ? r : yleft);
			line.p0 = v2f(0.f,                       (float)by);
			line.p1 = v2f((float)target->width - 1.f, (float)by);
			_r_sw_rasterize_gizmo(target, &line, 0, full_clip, R_BlendMode_None);
		}

		for (R_PassNode *dbg_pass = passes->first; dbg_pass != 0; dbg_pass = dbg_pass->next)
		{
			if (dbg_pass->val.kind != R_PassKind_Gizmo) continue;
			R_BatchGroup2DList *groups = &dbg_pass->val.params_gizmo->groups;
			for (R_BatchGroup2DNode *group = groups->first; group != 0; group = group->next)
			{
				R_BatchList *batches = &group->batches;
				for (R_BatchNode *batch = batches->first; batch != 0; batch = batch->next)
				{
					usize inst_size = batches->bytes_per_inst;
					usize inst_count = batch->val.byte_count / inst_size;
					for (usize ii = 0; ii < inst_count; ii++)
					{
						R_GizmoInst *gi = (R_GizmoInst *)(batch->val.v + ii * inst_size);
						if (gi->kind != R_GizmoKind_Spline) continue;

						Vec4F32 dbg_green = v4f(0.f, 1.f, 0.f, 1.f);
						R_GizmoInst dbg_line = {0};
						dbg_line.kind      = R_GizmoKind_Line;
						dbg_line.color     = dbg_green;
						dbg_line.thickness = 0.f;

						R_Rect2DInst dbg_rect = {0};
						dbg_rect.colors[0] = dbg_green;
						dbg_rect.colors[1] = dbg_green;
						dbg_rect.colors[2] = dbg_green;
						dbg_rect.colors[3] = dbg_green;
						dbg_rect.white_texture_override = 1;

						Vec4F32 dbg_yellow = v4f(1.f, 1.f, 0.f, 1.f);
						R_GizmoInst bb_line = {0};
						bb_line.kind = R_GizmoKind_Line;
						bb_line.thickness = 0.f;

						bb_line.color = dbg_yellow;
						Rng2F32 sbb = gi->bounds;
						bb_line.p0 = v2f(sbb.min.x, sbb.min.y); bb_line.p1 = v2f(sbb.max.x, sbb.min.y);
						_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);
						bb_line.p0 = v2f(sbb.max.x, sbb.min.y); bb_line.p1 = v2f(sbb.max.x, sbb.max.y);
						_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);
						bb_line.p0 = v2f(sbb.max.x, sbb.max.y); bb_line.p1 = v2f(sbb.min.x, sbb.max.y);
						_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);
						bb_line.p0 = v2f(sbb.min.x, sbb.max.y); bb_line.p1 = v2f(sbb.min.x, sbb.min.y);
						_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);

						for (SplineBucket *sb = gi->spline_first; sb != 0; sb = sb->next)
						{
							for (u32 si = 0; si < sb->segment_count; si++)
							{
								Vec2F32 q0 = sb->points[3*si+0];
								Vec2F32 q1 = sb->points[3*si+1];
								Vec2F32 q2 = sb->points[3*si+2];
								Vec2F32 q3 = sb->points[3*si+3];

								Rng2F32 seg_bb = bezier3_bounds(q0, q1, q2, q3);
								bb_line.color = dbg_yellow;
								bb_line.p0 = v2f(seg_bb.min.x, seg_bb.min.y); bb_line.p1 = v2f(seg_bb.max.x, seg_bb.min.y);
								_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);
								bb_line.p0 = v2f(seg_bb.max.x, seg_bb.min.y); bb_line.p1 = v2f(seg_bb.max.x, seg_bb.max.y);
								_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);
								bb_line.p0 = v2f(seg_bb.max.x, seg_bb.max.y); bb_line.p1 = v2f(seg_bb.min.x, seg_bb.max.y);
								_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);
								bb_line.p0 = v2f(seg_bb.min.x, seg_bb.max.y); bb_line.p1 = v2f(seg_bb.min.x, seg_bb.min.y);
								_r_sw_rasterize_gizmo(target, &bb_line, 0, full_clip, R_BlendMode_None);

								dbg_line.p0 = q0; dbg_line.p1 = q1;
								_r_sw_rasterize_gizmo(target, &dbg_line, 0, full_clip, R_BlendMode_None);
								dbg_line.p0 = q2; dbg_line.p1 = q3;
								_r_sw_rasterize_gizmo(target, &dbg_line, 0, full_clip, R_BlendMode_None);

								Vec2F32 pts[4] = {q0, q1, q2, q3};
								for (u32 pi = 0; pi < 4; pi++)
								{
									dbg_rect.dst = rng2f(v2f(pts[pi].x - 4.f, pts[pi].y - 4.f),
									                     v2f(pts[pi].x + 4.f, pts[pi].y + 4.f));
									_r_sw_rasterize_rect(target, &dbg_rect, 0, full_clip, R_BlendMode_None);
								}
							}
							if (sb == gi->spline_last) break;
						}
					}
				}
			}
		}
	}
#endif

	lane_sync();
}

root_function void
r_window_present_frame(R_Handle window, R_Frame *frame)
{
	Win32_R_SW_Window *win = (Win32_R_SW_Window *)(usize)window.v;
	R_SW_Window *target = &frame->target;

	if (target->width == 0 || target->height == 0)
		return;

	_r_sw_blit(win, target);
}
