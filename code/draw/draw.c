#include "draw.h"

global_variable DR_Bucket *g_dr_lane_buckets[64];
global_variable DR_Local_Context dr_locals[64];

root_function void
dr_reset(void)
{
	u32 lane = lane_index();
	dr_locals[lane].active_bucket = 0;
	dr_locals[lane].prev_bucket = 0;
	dr_locals[lane].xform = mat3x3f_identity();
	dr_locals[lane].clip = rng2f(v2f(0, 0), v2f(1e9f, 1e9f));
	dr_locals[lane].transparency = 0.f;
	dr_locals[lane].tex_sample_kind = R_TexSampleKind_Nearest;
	dr_locals[lane].blend_mode = R_BlendMode_Normal;
	dr_locals[lane].fill_style = v4f(1.f, 1.f, 1.f, 1.f);
	dr_locals[lane].stroke_style = v4f(0.f, 0.f, 0.f, 1.f);
	dr_locals[lane].line_width = 1.f;
	dr_locals[lane].font_size = 16.f;
	dr_locals[lane].path_open = 0;
	dr_locals[lane].path_cursor = v2f(0.f, 0.f);
	g_dr_lane_buckets[lane] = 0;
}

root_function DR_Bucket *
dr_bucket_make(Arena *arena)
{
	DR_Bucket *bucket = push_struct(arena, DR_Bucket);
	bucket->next_bucket = 0;
	bucket->xform_stack[0] = mat3x3f_identity();
	bucket->xform_stack_count = 1;
	bucket->clip_stack[0] = rng2f(v2f(0, 0), v2f(1e9f, 1e9f));
	bucket->clip_stack_count = 1;
	bucket->transparency_stack[0] = 0.f;
	bucket->transparency_stack_count = 1;
	bucket->tex_sample_kind_stack[0] = R_TexSampleKind_Nearest;
	bucket->tex_sample_kind_stack_count = 1;
	bucket->blend_mode_stack[0] = R_BlendMode_Normal;
	bucket->blend_mode_stack_count = 1;
	bucket->passes.first = 0;
	bucket->passes.last = 0;
	bucket->passes.count = 0;
	return bucket;
}

root_function void
dr_bucket_push(DR_Bucket *bucket)
{
	dr_local.prev_bucket = dr_local.active_bucket;
	dr_local.active_bucket = bucket;
}

root_function void
dr_bucket_pop(void)
{
	dr_local.active_bucket = dr_local.prev_bucket;
}

root_function void
dr_publish_bucket(DR_Bucket *bucket)
{
	g_dr_lane_buckets[lane_index()] = bucket;
}

root_function void
dr_push_xform(Mat3x3F32 xform)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->xform_stack_count < DR_STACK_MAX);
	/* NOTE(yago.aispuro): se compone con el de arriba, si no anidar scopes no acumularia */
	Mat3x3F32 parent = b->xform_stack[b->xform_stack_count - 1];
	b->xform_stack[b->xform_stack_count++] = mat3x3f_mul(parent, xform);
	b->stack_gen++;
}

root_function void
dr_pop_xform(void)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->xform_stack_count > 1);
	b->xform_stack_count--;
	b->stack_gen++;
}

root_function void
dr_push_clip(Rng2F32 clip)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->clip_stack_count < DR_STACK_MAX);
	b->clip_stack[b->clip_stack_count++] = clip;
	b->stack_gen++;
}

root_function void
dr_pop_clip(void)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->clip_stack_count > 1);
	b->clip_stack_count--;
	b->stack_gen++;
}

root_function void
dr_push_blend_mode(enum R_BlendMode mode)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->blend_mode_stack_count < DR_STACK_MAX);
	b->blend_mode_stack[b->blend_mode_stack_count++] = mode;
	b->stack_gen++;
}

root_function void
dr_pop_blend_mode(void)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->blend_mode_stack_count > 1);
	b->blend_mode_stack_count--;
	b->stack_gen++;
}

root_function void
dr_push_transparency(float transparency)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->transparency_stack_count < DR_STACK_MAX);
	/* NOTE(yago.aispuro): se compone multiplicando opacidades: 1-(1-a)*(1-b) */
	float parent = b->transparency_stack[b->transparency_stack_count - 1];
	b->transparency_stack[b->transparency_stack_count++] =
		1.f - (1.f - parent) * (1.f - transparency);
	b->stack_gen++;
}

root_function void
dr_pop_transparency(void)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->transparency_stack_count > 1);
	b->transparency_stack_count--;
	b->stack_gen++;
}

root_function void
dr_push_tex_sample_kind(enum R_TexSampleKind kind)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->tex_sample_kind_stack_count < DR_STACK_MAX);
	b->tex_sample_kind_stack[b->tex_sample_kind_stack_count++] = kind;
	b->stack_gen++;
}

root_function void
dr_pop_tex_sample_kind(void)
{
	DR_Bucket *b = dr_local.active_bucket;
	assert(b != 0 && b->tex_sample_kind_stack_count > 1);
	b->tex_sample_kind_stack_count--;
	b->stack_gen++;
}

internal_function R_GizmoInst *
_dr_gizmo_push(Arena *arena)
{
	DR_Bucket *bucket = dr_local.active_bucket;
	assert(bucket != 0);
	enum R_BlendMode active_blend = bucket->blend_mode_stack[bucket->blend_mode_stack_count - 1];

	R_Pass *pass = 0;
	if (bucket->passes.last != 0 &&
		bucket->passes.last->val.kind == R_PassKind_Gizmo &&
		bucket->passes.last->val.blend_mode == active_blend)
		pass = &bucket->passes.last->val;
	else {
		pass = r_pass_list_push(arena, &bucket->passes, R_PassKind_Gizmo);
		pass->blend_mode = active_blend;
	}

	R_BatchGroup2DList *groups = &pass->params_gizmo->groups;
	R_BatchGroup2DNode *group = groups->last;

	if (group == 0 || bucket->stack_gen != bucket->last_cmd_stack_gen)
	{
		group = push_struct(arena, R_BatchGroup2DNode);
		group->params.xform        = bucket->xform_stack[bucket->xform_stack_count - 1];
		group->params.clip         = bucket->clip_stack[bucket->clip_stack_count - 1];
		group->params.transparency = bucket->transparency_stack[bucket->transparency_stack_count - 1];
		group->batches = r_batch_list_make(sizeof(R_GizmoInst));
		queue_push(groups->first, groups->last, group);
		groups->count++;
	}

	R_GizmoInst *inst = (R_GizmoInst *)r_batch_list_push_inst(arena, &group->batches, 256);
	bucket->last_cmd_stack_gen = bucket->stack_gen;
	return inst;
}

root_function R_Rect2DInst *
dr_rect2d_ex(Rng2F32 dst, Vec4F32 colors[4], float corner_radii[4], float border_thickness)
{
	DR_Bucket *bucket = dr_local.active_bucket;
	assert(bucket != 0);
	enum R_BlendMode active_blend = bucket->blend_mode_stack[bucket->blend_mode_stack_count - 1];
	Arena *arena = r_frame_arena();

	R_Pass *pass = 0;
	if (bucket->passes.last != 0 &&
		bucket->passes.last->val.kind == R_PassKind_UI &&
		bucket->passes.last->val.blend_mode == active_blend)
		pass = &bucket->passes.last->val;
	else {
		pass = r_pass_list_push(arena, &bucket->passes, R_PassKind_UI);
		pass->blend_mode = active_blend;
	}

	R_BatchGroup2DList *groups = &pass->params_ui->groups;
	R_BatchGroup2DNode *group = groups->last;

	if (group == 0 || bucket->stack_gen != bucket->last_cmd_stack_gen)
	{
		group = push_struct(arena, R_BatchGroup2DNode);
		group->params.tex = r_handle_zero();
		group->params.tex_sample_kind = bucket->tex_sample_kind_stack[bucket->tex_sample_kind_stack_count - 1];
		group->params.xform           = bucket->xform_stack[bucket->xform_stack_count - 1];
		group->params.clip            = bucket->clip_stack[bucket->clip_stack_count - 1];
		group->params.transparency    = bucket->transparency_stack[bucket->transparency_stack_count - 1];
		group->batches = r_batch_list_make(sizeof(R_Rect2DInst));
		queue_push(groups->first, groups->last, group);
		groups->count++;
	}

	R_Rect2DInst *inst = (R_Rect2DInst *)r_batch_list_push_inst(arena, &group->batches, 256);
	inst->dst = dst;
	inst->colors[0] = colors[0];
	inst->colors[1] = colors[1];
	inst->colors[2] = colors[2];
	inst->colors[3] = colors[3];
	inst->corner_radii[0] = corner_radii[0];
	inst->corner_radii[1] = corner_radii[1];
	inst->corner_radii[2] = corner_radii[2];
	inst->corner_radii[3] = corner_radii[3];
	inst->border_thickness = border_thickness;
	inst->white_texture_override = 1;

	bucket->last_cmd_stack_gen = bucket->stack_gen;
	return inst;
}

root_function R_Rect2DInst *
dr_rect2d(Rng2F32 dst, Vec4F32 color, float corner_radius, float border_thickness)
{
	Vec4F32 colors[4] = { color, color, color, color };
	float radii[4] = { corner_radius, corner_radius, corner_radius, corner_radius };
	return dr_rect2d_ex(dst, colors, radii, border_thickness);
}

root_function R_Rect2DInst *
dr_img2d(Rng2F32 dst, Rng2F32 src, R_Handle tex, Vec4F32 tint, float corner_radius)
{
	DR_Bucket *bucket = dr_local.active_bucket;
	assert(bucket != 0);
	enum R_BlendMode active_blend = bucket->blend_mode_stack[bucket->blend_mode_stack_count - 1];
	Arena *arena = r_frame_arena();

	R_Pass *pass = 0;
	if (bucket->passes.last != 0 &&
		bucket->passes.last->val.kind == R_PassKind_UI &&
		bucket->passes.last->val.blend_mode == active_blend)
		pass = &bucket->passes.last->val;
	else {
		pass = r_pass_list_push(arena, &bucket->passes, R_PassKind_UI);
		pass->blend_mode = active_blend;
	}

	R_BatchGroup2DList *groups = &pass->params_ui->groups;
	R_BatchGroup2DNode *group = groups->last;

	b32 needs_new_group = (group == 0 ||
		bucket->stack_gen != bucket->last_cmd_stack_gen ||
		!r_handle_match(group->params.tex, tex));

	if (needs_new_group)
	{
		group = push_struct(arena, R_BatchGroup2DNode);
		group->params.tex             = tex;
		group->params.tex_sample_kind = bucket->tex_sample_kind_stack[bucket->tex_sample_kind_stack_count - 1];
		group->params.xform           = bucket->xform_stack[bucket->xform_stack_count - 1];
		group->params.clip            = bucket->clip_stack[bucket->clip_stack_count - 1];
		group->params.transparency    = bucket->transparency_stack[bucket->transparency_stack_count - 1];
		group->batches = r_batch_list_make(sizeof(R_Rect2DInst));
		queue_push(groups->first, groups->last, group);
		groups->count++;
	}

	R_Rect2DInst *inst = (R_Rect2DInst *)r_batch_list_push_inst(arena, &group->batches, 256);
	inst->dst             = dst;
	inst->src             = src;
	inst->colors[0]       = tint;
	inst->colors[1]       = tint;
	inst->colors[2]       = tint;
	inst->colors[3]       = tint;
	inst->corner_radii[0] = corner_radius;
	inst->corner_radii[1] = corner_radius;
	inst->corner_radii[2] = corner_radius;
	inst->corner_radii[3] = corner_radius;
	inst->white_texture_override = 0;

	bucket->last_cmd_stack_gen = bucket->stack_gen;
	return inst;
}

root_function R_GizmoInst *
dr_line2d(Vec2F32 p0, Vec2F32 p1, Vec4F32 color, float thickness)
{
	Arena *arena = r_frame_arena();
	R_GizmoInst *inst = _dr_gizmo_push(arena);
	inst->kind      = R_GizmoKind_Line;
	inst->color     = color;
	inst->thickness = thickness;
	inst->p0        = p0;
	inst->p1        = p1;
	return inst;
}

root_function R_GizmoInst *
dr_bezier2d(Vec2F32 cp0, Vec2F32 cp1, Vec2F32 cp2, Vec2F32 cp3, Vec4F32 color, float thickness)
{
	Arena *arena = r_frame_arena();
	R_GizmoInst *inst = _dr_gizmo_push(arena);
	inst->kind      = R_GizmoKind_Bezier3;
	inst->color     = color;
	inst->thickness = thickness;
	inst->p0        = cp0;
	inst->p1        = cp1;
	inst->p2        = cp2;
	inst->p3        = cp3;

	Rng2F32 bb = bezier3_bounds(cp0, cp1, cp2, cp3);
	float pad = thickness + 1.f;
	inst->bounds = rng2f(v2f(bb.min.x - pad, bb.min.y - pad),
		v2f(bb.max.x + pad, bb.max.y + pad));
	return inst;
}

root_function R_GizmoInst *
dr_spline2d(SplineBucket *first, SplineBucket *last, Vec4F32 color, Vec4F32 fill_color,
	float thickness)
{
	Arena *arena = r_frame_arena();
	R_GizmoInst *inst = _dr_gizmo_push(arena);
	inst->kind         = R_GizmoKind_Spline;
	inst->color        = color;
	inst->fill_color   = fill_color;
	inst->thickness    = thickness;
	inst->spline_first = first;
	inst->spline_last  = last;

	float min_x = 1e9f, max_x = -1e9f;
	float min_y = 1e9f, max_y = -1e9f;
	for (SplineBucket *b = first; b != 0; b = b->next)
	{
		for (u32 i = 0; i < b->segment_count; i++)
		{
			Rng2F32 bb = bezier3_bounds(b->points[3*i+0], b->points[3*i+1],
				b->points[3*i+2], b->points[3*i+3]);
			if (bb.min.x < min_x) min_x = bb.min.x;
			if (bb.max.x > max_x) max_x = bb.max.x;
			if (bb.min.y < min_y) min_y = bb.min.y;
			if (bb.max.y > max_y) max_y = bb.max.y;
		}
		if (b == last) break;
	}
	float pad = thickness + 1.f;
	inst->bounds = rng2f(v2f(min_x - pad, min_y - pad),
		v2f(max_x + pad, max_y + pad));
	return inst;
}

root_function void
dr_begin_path(void)
{
	dr_local.path_open         = 1;
	dr_local.path_cursor       = v2f(0.f, 0.f);
	dr_local.path_start        = v2f(0.f, 0.f);
	dr_local.path_bucket_first = 0;
	dr_local.path_bucket_last  = 0;
}

root_function void
dr_move_to(Vec2F32 p)
{
	Arena *arena = r_frame_arena();
	SplineBucket *bucket = push_struct(arena, SplineBucket);
	bucket->next             = 0;
	bucket->prev             = dr_local.path_bucket_last;
	bucket->points           = push_array(arena, Vec2F32, 3 * 256 + 1);
	bucket->segment_count    = 0;
	bucket->segment_capacity = 256;
	bucket->points[0]        = p;

	if (dr_local.path_bucket_last != 0) dr_local.path_bucket_last->next = bucket;
	else                                dr_local.path_bucket_first      = bucket;
	dr_local.path_bucket_last = bucket;

	dr_local.path_cursor = p;
	dr_local.path_start  = p;
}

root_function void
dr_line_to(Vec2F32 p)
{
	dr_line2d(dr_local.path_cursor, p, dr_local.stroke_style, dr_local.line_width);
	SplineBucket *bucket = dr_local.path_bucket_last;
	if (bucket != 0 && bucket->segment_count < bucket->segment_capacity)
	{
		Vec2F32 p0 = dr_local.path_cursor;
		u32 base = 3 * bucket->segment_count;
		bucket->points[base + 1] = v2f(p0.x + (p.x - p0.x) / 3.f,
		                               p0.y + (p.y - p0.y) / 3.f);
		bucket->points[base + 2] = v2f(p0.x + 2.f * (p.x - p0.x) / 3.f,
		                               p0.y + 2.f * (p.y - p0.y) / 3.f);
		bucket->points[base + 3] = p;
		bucket->segment_count++;
	}
	dr_local.path_cursor = p;
}

root_function void
dr_bezier_to(Vec2F32 cp1, Vec2F32 cp2, Vec2F32 p)
{
	dr_bezier2d(dr_local.path_cursor, cp1, cp2, p, dr_local.stroke_style, dr_local.line_width);
	SplineBucket *bucket = dr_local.path_bucket_last;
	if (bucket != 0 && bucket->segment_count < bucket->segment_capacity)
	{
		u32 base = 3 * bucket->segment_count;
		bucket->points[base + 1] = cp1;
		bucket->points[base + 2] = cp2;
		bucket->points[base + 3] = p;
		bucket->segment_count++;
	}
	dr_local.path_cursor = p;
}

root_function void
dr_close_path(void)
{
	dr_line_to(dr_local.path_start);
	dr_local.path_open = 0;
}

root_function void
dr_fill(Vec4F32 color)
{
	if (dr_local.path_bucket_first == 0) return;

	for (SplineBucket *bucket = dr_local.path_bucket_first; bucket != 0; bucket = bucket->next)
	{
		if (bucket->segment_count == 0) continue;
		u32 last = 3 * bucket->segment_count;
		if ((bucket->points[last].x == bucket->points[0].x &&
		     bucket->points[last].y == bucket->points[0].y) ||
		    bucket->segment_count >= bucket->segment_capacity)
			continue;
		Vec2F32 p0 = bucket->points[last];
		Vec2F32 p1 = bucket->points[0];
		bucket->points[last + 1] = v2f(p0.x + (p1.x - p0.x) / 3.f,
		                               p0.y + (p1.y - p0.y) / 3.f);
		bucket->points[last + 2] = v2f(p0.x + 2.f * (p1.x - p0.x) / 3.f,
		                               p0.y + 2.f * (p1.y - p0.y) / 3.f);
		bucket->points[last + 3] = p1;
		bucket->segment_count++;
	}

	dr_spline2d(dr_local.path_bucket_first, dr_local.path_bucket_last, v4f_0(), color, 0.f);
}

root_function void
dr_stroke_style(Vec4F32 color, float thickness)
{
	dr_local.stroke_style = color;
	dr_local.line_width = thickness;
}

root_function void
dr_blur(Rng2F32 dst, Rng2F32 src, R_Handle tex, f32 blur_size)
{
	// NOTE(user): Blur pass: sample [tex] at [src] with Gaussian kernel, write to [dst].
	DR_Bucket *bucket = dr_local.active_bucket;
	assert(bucket != 0);
	Arena *arena = r_frame_arena();
	R_Pass *pass = r_pass_list_push(arena, &bucket->passes, R_PassKind_Blur);
	pass->params_blur->tex       = tex;
	pass->params_blur->src       = src;
	pass->params_blur->dst       = dst;
	pass->params_blur->blur_size = blur_size;
	bucket->last_cmd_stack_gen   = bucket->stack_gen;
}

root_function void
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

root_function Vec2F32
dr_text2d(Vec2F32 pos, String8 text, float font_size, Vec4F32 fill_color, Vec4F32 stroke_color)
{
	Arena *arena = r_frame_arena();
	Vec2F32 cursor = pos;
	for (usize i = 0; i < text.size;)
	{
		u32 codepoint = 0;
		u32 byte_count = 0;
		string8_codepoint(text.str + i, &codepoint, &byte_count);
		i += byte_count;

		f32 advance = 0.f;
		fnt_draw_glyph(arena, codepoint, font_size, cursor.x, cursor.y, stroke_color, fill_color, &advance);
		cursor.x += advance;
	}
	return cursor;
}

root_function R_PassList *
dr_window_submit(R_Handle window)
{
	assert(lane_index() == 0);
	DR_Bucket *first = 0;
	DR_Bucket *last = 0;
	for (u32 lane = 0; lane < lane_count(); lane++)
	{
		DR_Bucket *b = g_dr_lane_buckets[lane];
		if (b == 0) continue;
		if (first == 0) { first = b; last = b; }
		else { last->next_bucket = b; last = b; }
	}
	if (first == 0) return 0;
	r_window_submit(window, &first->passes);
	return &first->passes;
}

global_variable u8 g_dr_main_to_lane_ring_memory[dr_ring_size];
global_variable u8 g_dr_lane_to_main_ring_memory[dr_ring_size];
global_variable GuardedRing g_dr_main_to_lane_ring;
global_variable GuardedRing g_dr_lane_to_main_ring;

root_function void
dr_rings_init(void)
{
	g_dr_main_to_lane_ring = guarded_ring_make(g_dr_main_to_lane_ring_memory, dr_ring_size);
	g_dr_lane_to_main_ring = guarded_ring_make(g_dr_lane_to_main_ring_memory, dr_ring_size);
}

root_function b32
dr_submit_frame(R_Frame *frame)
{
	DR_Msg msg = {0};
	msg.kind  = DR_MsgKind_RenderFrame;
	msg.frame = frame;
	return guarded_ring_push_or_wait(&g_dr_main_to_lane_ring, &msg, sizeof(msg), 0);
}

root_function void
dr_submit_quit(void)
{
	DR_Msg msg = {0};
	msg.kind = DR_MsgKind_Quit;
	guarded_ring_push_or_wait(&g_dr_main_to_lane_ring, &msg, sizeof(msg), 1000);
}

root_function b32
dr_pop_event(DR_Event *event_out)
{
	return guarded_ring_pop_or_wait(&g_dr_lane_to_main_ring, event_out, sizeof(*event_out), 0);
}

/* NOTE(yago.aispuro): solo el lane 0 toca el ring y reparte el mensaje con lane_sync_ptr; si cada
 * lane leyese por su cuenta el main podría publicar entre la lectura de un lane y la de otro, unos
 * entrarían en r_frame_rasterize y otros no, y sus barreras internas descuadrarían */
root_function b32
dr_tick(void)
{
	DR_Msg msg = {0};

	if (lane_index() == 0)
		guarded_ring_pop_or_wait(&g_dr_main_to_lane_ring, &msg, sizeof(msg), 2);

	lane_sync_ptr(&msg, 0);

	if (msg.kind == DR_MsgKind_Quit)
		return 0;

	if (msg.kind == DR_MsgKind_RenderFrame)
	{
		r_frame_rasterize(msg.frame);

		if (lane_index() == 0)
		{
			DR_Event event = {0};
			event.kind  = DR_EventKind_FrameRendered;
			event.frame = msg.frame;
			guarded_ring_push_or_wait(&g_dr_lane_to_main_ring, &event, sizeof(event), 100);
		}
	}

	return 1;
}
