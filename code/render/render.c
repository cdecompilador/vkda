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
	R_Handle tex;        // source texture
	Rng2F32  src;        // UV source rect in texture (0..1)
	Rng2F32  dst;        // destination rect in screen pixels
	f32      blur_size;  // Gaussian sigma in texels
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

global_variable float r_dt;
global_variable float r_target_dt;
global_variable u64 r_frame_start_ticks;
global_variable R_Frame r_frame_pool[R_FRAME_COUNT];
global_variable u32 r_frame_write_idx;
global_variable R_Frame *r_active_frame;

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


