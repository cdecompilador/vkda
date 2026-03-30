#define r_hook func

enum R_Tex2DFormat
{
	R_Tex2DFormat_R8,
	R_Tex2DFormat_RG8,
	R_Tex2DFormat_RGBA8,
	R_Tex2DFormat_COUNT,
};

enum R_ResourceKind
{
	R_ResourceKind_Nil,
	R_ResourceKind_Static,
	R_ResourceKind_Dynamic,
	R_ResourceKind_COUNT,
};

enum R_TexSampleKind
{
	R_TexSampleKind_Nearest,
	R_TexSampleKind_Linear,
	R_TexSampleKind_COUNT,
};

enum R_PassKind
{
	R_PassKind_UI,
	R_PassKind_Gizmo,
	R_PassKind_Blur,
	R_PassKind_COUNT,
};

enum R_BlendMode
{
	R_BlendMode_None,
	R_BlendMode_Normal,
	R_BlendMode_Premul,
	R_BlendMode_Additive,
	R_BlendMode_Multiply,
	R_BlendMode_COUNT,
};

enum R_GizmoKind
{
	R_GizmoKind_Line,
	R_GizmoKind_Bezier3,
	R_GizmoKind_Spline,
	R_GizmoKind_Glyph,
};

struct R_Handle
{
	u64 v;
};

struct R_Rect2DInst
{
	Rng2F32 dst;
	Rng2F32 src;
	Vec4F32 colors[4];
	float corner_radii[4];
	float border_thickness;
	float shear;
	b32   white_texture_override;
};

struct SplineBucket
{
	SplineBucket *next;
	SplineBucket *prev;
	Vec2F32 *points;
	u32 segment_count;
	u32 segment_capacity;
};

struct R_GizmoInst
{
	R_GizmoKind kind;
	Vec4F32 color;
	float thickness;
	b32 filled;
	Vec4F32 fill_color;
	Vec2F32 p0;
	Vec2F32 p1;
	Vec2F32 p2;
	Vec2F32 p3;
	Rng2F32 bounds;
	SplineBucket *spline_first;
	SplineBucket *spline_last;
	struct { u32 codepoint; f32 font_size; u32 font_id; } glyph;
};

struct R_Batch
{
	u8    *v;
	usize  byte_count;
	usize  byte_cap;
};

struct R_BatchNode
{
	R_BatchNode *next;
	R_Batch      val;
};

struct R_BatchList
{
	R_BatchNode *first;
	R_BatchNode *last;
	usize               batch_count;
	usize               total_inst_count;
	usize               bytes_per_inst;
};

struct R_BatchGroup2DParams
{
	R_Handle tex;
	enum R_TexSampleKind tex_sample_kind;
	Mat3x3F32 xform;
	Rng2F32 clip;
	float transparency;
};

struct R_BatchGroup2DNode
{
	R_BatchGroup2DNode  *next;
	R_BatchGroup2DParams params;
	R_BatchList          batches;
};

struct R_BatchGroup2DList
{
	R_BatchGroup2DNode *first;
	R_BatchGroup2DNode *last;
	usize				count;
};

struct R_PassParams_UI
{
	R_BatchGroup2DList groups;
};

struct R_PassParams_Gizmo
{
	R_BatchGroup2DList groups;
};

struct R_PassParams_Blur
{
	Rng2F32 clip;
	float          blur_size;
};

struct R_Pass
{
	R_PassKind kind;
	enum R_BlendMode blend_mode;
	union
	{
		void				*params;
		R_PassParams_UI     *params_ui;
		R_PassParams_Gizmo  *params_gizmo;
		R_PassParams_Blur   *params_blur;
	};
};

struct R_PassNode
{
	R_PassNode *next;
	R_Pass      val;
};

struct R_PassList
{
	R_PassNode *first;
	R_PassNode *last;
	usize              count;
};

#define DR_STACK_MAX 64

struct DR_Bucket
{
	R_PassList passes;
	u32 stack_gen;
	u32 last_cmd_stack_gen;

	Mat3x3F32 xform_stack[DR_STACK_MAX];
	u32 xform_stack_count;

	Rng2F32 clip_stack[DR_STACK_MAX];
	u32 clip_stack_count;

	float transparency_stack[DR_STACK_MAX];
	u32 transparency_stack_count;

	R_TexSampleKind tex_sample_kind_stack[DR_STACK_MAX];
	u32 tex_sample_kind_stack_count;

	enum R_BlendMode blend_mode_stack[DR_STACK_MAX];
	u32 blend_mode_stack_count;
};

local_variable DR_Bucket *dr_active_bucket;

func R_Handle
r_handle_zero(void)
{
	R_Handle r = {0};
	return r;
}

func b32
r_handle_match(R_Handle a, R_Handle b)
{
	return a.v == b.v;
}

func R_BatchList
r_batch_list_make(usize inst_size)
{
	R_BatchList r = {0};
	r.bytes_per_inst = inst_size;
	return r;
}

func void *
r_batch_list_push_inst(Arena *arena, R_BatchList *list, usize batch_inst_cap)
{
	R_BatchNode *node = list->last;
	usize inst_size = list->bytes_per_inst;

	if (node == 0 || node->val.byte_count + inst_size > node->val.byte_cap)
	{
		node = push_struct(arena, R_BatchNode);
		node->val.byte_cap = batch_inst_cap * inst_size;
		node->val.v = push_array(arena, u8, node->val.byte_cap);
		node->val.byte_count = 0;
		queue_push(list->first, list->last, node);
		list->batch_count++;
	}

	void *result = node->val.v + node->val.byte_count;
	node->val.byte_count += inst_size;
	list->total_inst_count++;
	mem_zero(result, inst_size);
	return result;
}

func R_Pass *
r_pass_list_push(Arena *arena, R_PassList *list, enum R_PassKind kind)
{
	R_PassNode *node = push_struct(arena, R_PassNode);
	node->val.kind = kind;

	switch (kind)
	{
	case R_PassKind_UI:
		node->val.params_ui = push_struct(arena, R_PassParams_UI);
		break;
	case R_PassKind_Gizmo:
		node->val.params_gizmo = push_struct(arena, R_PassParams_Gizmo);
		break;
	case R_PassKind_Blur:
		node->val.params_blur = push_struct(arena, R_PassParams_Blur);
		break;
	default:
		break;
	}

	queue_push(list->first, list->last, node);
	list->count++;
	return &node->val;
}

struct R_SW_Window
{
	u32  *pixels;
	usize pixels_reserved;
	u32   width;
	u32   height;
};

#define R_FRAME_COUNT 3

struct R_Frame
{
	Arena       arena;
	R_PassList *passes;
	R_SW_Window target;
};

global_variable Arena *r_arena;
global_variable float r_dt;
global_variable float r_target_dt;
global_variable u64 r_frame_start_ticks;
global_variable R_Frame r_frame_pool[R_FRAME_COUNT];
global_variable u32 r_frame_write_idx;
global_variable R_Frame *r_active_frame;

func void
r_init(Arena *arena)
{
	r_arena = arena;
}

r_hook R_Handle         r_tex2d_alloc(enum R_ResourceKind kind, Vec2S32 size, enum R_Tex2DFormat format, void *data);
r_hook void             r_tex2d_release(R_Handle texture);
r_hook enum R_ResourceKind r_kind_from_tex2d(R_Handle texture);
r_hook Vec2S32          r_size_from_tex2d(R_Handle texture);
r_hook enum R_Tex2DFormat r_format_from_tex2d(R_Handle texture);
r_hook void             r_fill_tex2d_region(R_Handle texture, Rng2S32 subrect, void *data);
r_hook R_Handle         r_tex2d_load_from_file(Arena *scratch, String8 path);

func void
r_window_submit(R_Handle window, R_PassList *passes)
{
	(void)window;
	assert(r_active_frame != 0);
	r_active_frame->passes = passes;
}

func Arena *
r_frame_arena(void)
{
	return &r_active_frame->arena;
}

func void
r_begin_frame(void)
{
	if (r_frame_start_ticks != 0)
	{
		u64 pre_sleep_ticks = os_get_ticks();
		u64 pre_sleep_elapsed = pre_sleep_ticks - r_frame_start_ticks;

		if (r_target_dt > 0.f)
		{
			float remaining_s;
			do {
				u64 elapsed = os_get_ticks() - r_frame_start_ticks;
				remaining_s = r_target_dt - (float)elapsed / (float)g_os_ticks_freq;
				if (remaining_s > 0.002f)
					os_sleep_ms(1);
			} while (remaining_s > 0.f);
		}

		u64 post_sleep_ticks = os_get_ticks();
		u64 total_elapsed = post_sleep_ticks - r_frame_start_ticks;
		r_dt = (float)total_elapsed / (float)g_os_ticks_freq;
	}
	r_frame_start_ticks = os_get_ticks();

	u32 slot = r_frame_write_idx % R_FRAME_COUNT;
	r_active_frame = &r_frame_pool[slot];
	arena_clear(&r_active_frame->arena);
	r_active_frame->passes = 0;
}

func R_Frame *
r_end_frame(void)
{
	R_Frame *frame = r_active_frame;
	r_frame_write_idx++;
	return frame;
}

func DR_Bucket *
dr_bucket_make(Arena *arena)
{
	DR_Bucket *bucket = push_struct(arena, DR_Bucket);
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
	return bucket;
}

func void
dr_bucket_set(DR_Bucket *bucket)
{
	dr_active_bucket = bucket;
}

func DR_Bucket *
dr_bucket_get(void)
{
	return dr_active_bucket;
}

func R_PassList *
dr_pass_list(DR_Bucket *bucket)
{
	return &bucket->passes;
}

func R_Rect2DInst *
dr_rect(Arena *arena, Rng2F32 dst, Vec4F32 color, float corner_radius, float border_thickness)
{
	DR_Bucket *bucket = dr_active_bucket;
	assert(bucket != 0);
	enum R_BlendMode active_blend = bucket->blend_mode_stack[bucket->blend_mode_stack_count - 1];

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
	inst->colors[0] = color;
	inst->colors[1] = color;
	inst->colors[2] = color;
	inst->colors[3] = color;
	inst->corner_radii[0] = corner_radius;
	inst->corner_radii[1] = corner_radius;
	inst->corner_radii[2] = corner_radius;
	inst->corner_radii[3] = corner_radius;
	inst->border_thickness = border_thickness;
	inst->white_texture_override = 1;

	bucket->last_cmd_stack_gen = bucket->stack_gen;
	return inst;
}

func R_GizmoInst *
r_draw_char(Arena *frame_arena, char glyph_index, f32 font_size, f32 cursor_x, f32 cursor_y, Vec4F32 cont_color, Vec4F32 fill_color, f32 *advance)
{
	fnt_draw_glyph(frame_arena, (u32)glyph_index, font_size,
	               cursor_x, cursor_y, cont_color, fill_color, advance);
	return 0;
}

func R_Rect2DInst *
dr_img(Arena *arena, Rng2F32 dst, Rng2F32 src, R_Handle tex, Vec4F32 tint, float corner_radius)
{
	DR_Bucket *bucket = dr_active_bucket;
	assert(bucket != 0);
	enum R_BlendMode active_blend = bucket->blend_mode_stack[bucket->blend_mode_stack_count - 1];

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
		group->params.tex = tex;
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
	inst->src = src;
	inst->colors[0] = tint;
	inst->colors[1] = tint;
	inst->colors[2] = tint;
	inst->colors[3] = tint;
	inst->corner_radii[0] = corner_radius;
	inst->corner_radii[1] = corner_radius;
	inst->corner_radii[2] = corner_radius;
	inst->corner_radii[3] = corner_radius;
	inst->white_texture_override = 0;

	bucket->last_cmd_stack_gen = bucket->stack_gen;
	return inst;
}

func R_GizmoInst *
_dr_gizmo_push(Arena *arena)
{
	DR_Bucket *bucket = dr_active_bucket;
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

func R_GizmoInst *
dr_line(Arena *arena, Vec2F32 p0, Vec2F32 p1, Vec4F32 color, float thickness)
{
	R_GizmoInst *inst = _dr_gizmo_push(arena);
	inst->kind      = R_GizmoKind_Line;
	inst->color     = color;
	inst->thickness = thickness;
	inst->p0        = p0;
	inst->p1        = p1;
	return inst;
}

func R_GizmoInst *
dr_bezier3(Arena *arena, Vec2F32 cp0, Vec2F32 cp1, Vec2F32 cp2, Vec2F32 cp3,
           Vec4F32 color, float thickness)
{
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

func void
dr_spline_bucket_set(SplineBucket *bucket, u32 idx,
                     Vec2F32 p0, Vec2F32 cp1, Vec2F32 cp2, Vec2F32 p3)
{
	assert(idx < bucket->segment_capacity);
	bucket->points[3 * idx + 0] = p0;
	bucket->points[3 * idx + 1] = cp1;
	bucket->points[3 * idx + 2] = cp2;
	bucket->points[3 * idx + 3] = p3;
	if (idx >= bucket->segment_count)
		bucket->segment_count = idx + 1;
}

func R_GizmoInst *
dr_spline(Arena *arena, SplineBucket *first, SplineBucket *last,
          Vec4F32 color, float thickness)
{
	R_GizmoInst *inst = _dr_gizmo_push(arena);
	inst->kind         = R_GizmoKind_Spline;
	inst->color        = color;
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

func void
dr_push_xform(Mat3x3F32 xform)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->xform_stack_count < DR_STACK_MAX);
	b->xform_stack[b->xform_stack_count++] = xform;
	b->stack_gen++;
}

func void
dr_pop_xform(void)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->xform_stack_count > 1);
	b->xform_stack_count--;
	b->stack_gen++;
}

func void
dr_push_clip(Rng2F32 clip)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->clip_stack_count < DR_STACK_MAX);
	b->clip_stack[b->clip_stack_count++] = clip;
	b->stack_gen++;
}

func void
dr_pop_clip(void)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->clip_stack_count > 1);
	b->clip_stack_count--;
	b->stack_gen++;
}

func void
dr_push_blend_mode(enum R_BlendMode mode)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->blend_mode_stack_count < DR_STACK_MAX);
	b->blend_mode_stack[b->blend_mode_stack_count++] = mode;
	b->stack_gen++;
}

func void
dr_pop_blend_mode(void)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->blend_mode_stack_count > 1);
	b->blend_mode_stack_count--;
	b->stack_gen++;
}

func void
dr_push_transparency(float transparency)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->transparency_stack_count < DR_STACK_MAX);
	b->transparency_stack[b->transparency_stack_count++] = transparency;
	b->stack_gen++;
}

func void
dr_pop_transparency(void)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->transparency_stack_count > 1);
	b->transparency_stack_count--;
	b->stack_gen++;
}

func void
dr_push_tex_sample_kind(enum R_TexSampleKind kind)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->tex_sample_kind_stack_count < DR_STACK_MAX);
	b->tex_sample_kind_stack[b->tex_sample_kind_stack_count++] = kind;
	b->stack_gen++;
}

func void
dr_pop_tex_sample_kind(void)
{
	DR_Bucket *b = dr_active_bucket;
	assert(b != 0 && b->tex_sample_kind_stack_count > 1);
	b->tex_sample_kind_stack_count--;
	b->stack_gen++;
}

#ifdef VKDA_SW_R
#include "../fnt/font_data.gen.c"
#include "../fnt/font.c"
#include "sw_render.c"
#endif
