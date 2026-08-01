#pragma once

#include "../render/render.h"
#include "../fnt/font.h"

#define DR_STACK_MAX 64

struct DR_Bucket
{
	struct DR_Bucket *next_bucket;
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
typedef struct DR_Bucket DR_Bucket;

struct DR_Local_Context
{
	DR_Bucket *active_bucket;
	DR_Bucket *prev_bucket;
	Mat3x3F32  xform;
	Rng2F32    clip;
	float      transparency;
	R_TexSampleKind tex_sample_kind;
	R_BlendMode blend_mode;
	Vec4F32    fill_style;
	Vec4F32    stroke_style;
	float      line_width;
	float      font_size;
	b32        path_open;
	Vec2F32    path_cursor;
	Vec2F32    path_start;
	SplineBucket *path_bucket_first;
	SplineBucket *path_bucket_last;
};
typedef struct DR_Local_Context DR_Local_Context;

#define dr_local (dr_locals[lane_index()])

#define _dr_scope_loop(start, end) for(int _i_ = ((start), 0); _i_ == 0; (_i_ += 1, (end)))
#define dr_bucket_scope(arena, bucket_var) _dr_scope_loop((bucket_var = dr_bucket_make(arena), dr_bucket_push(bucket_var)), dr_bucket_pop())
#define r_frame_scope(frame_var) _dr_scope_loop(r_begin_frame(), (frame_var = r_end_frame()))
#define dr_transform2d(xform_arg) _dr_scope_loop(dr_push_xform(xform_arg), dr_pop_xform())
#define dr_clip_rect(rect_arg) _dr_scope_loop(dr_push_clip(rect_arg), dr_pop_clip())

enum DR_MsgKind
{
	DR_MsgKind_Nil,
	DR_MsgKind_RenderFrame,
	DR_MsgKind_Quit,
};
typedef enum DR_MsgKind DR_MsgKind;

struct DR_Msg
{
	DR_MsgKind kind;
	R_Frame   *frame;
};
typedef struct DR_Msg DR_Msg;

enum DR_EventKind
{
	DR_EventKind_Nil,
	DR_EventKind_FrameRendered,
};
typedef enum DR_EventKind DR_EventKind;

struct DR_Event
{
	DR_EventKind kind;
	R_Frame     *frame;
};
typedef struct DR_Event DR_Event;

#define dr_ring_size kb(64)

root_function void       dr_reset(void);
root_function DR_Bucket *dr_bucket_make(Arena *arena);
root_function void       dr_bucket_push(DR_Bucket *bucket);
root_function void       dr_bucket_pop(void);
root_function void       dr_publish_bucket(DR_Bucket *bucket);

root_function void dr_push_xform(Mat3x3F32 xform);
root_function void dr_pop_xform(void);
root_function void dr_push_clip(Rng2F32 clip);
root_function void dr_pop_clip(void);
root_function void dr_push_blend_mode(enum R_BlendMode mode);
root_function void dr_pop_blend_mode(void);
root_function void dr_push_transparency(float transparency);
root_function void dr_pop_transparency(void);
root_function void dr_push_tex_sample_kind(enum R_TexSampleKind kind);
root_function void dr_pop_tex_sample_kind(void);

root_function R_Rect2DInst *dr_rect2d(Rng2F32 dst, Vec4F32 color, float corner_radius,
                                      float border_thickness);
/* NOTE(yago.aispuro): indices de colors y corner_radii: 0=arriba-izq, 1=arriba-der,
 * 2=abajo-izq, 3=abajo-der */
root_function R_Rect2DInst *dr_rect2d_ex(Rng2F32 dst, Vec4F32 colors[4], float corner_radii[4],
                                         float border_thickness);
root_function R_Rect2DInst *dr_img2d(Rng2F32 dst, Rng2F32 src, R_Handle tex, Vec4F32 tint,
                                     float corner_radius);
root_function R_GizmoInst  *dr_line2d(Vec2F32 p0, Vec2F32 p1, Vec4F32 color, float thickness);
root_function R_GizmoInst  *dr_bezier2d(Vec2F32 cp0, Vec2F32 cp1, Vec2F32 cp2, Vec2F32 cp3,
                                        Vec4F32 color, float thickness);
root_function R_GizmoInst  *dr_spline2d(SplineBucket *first, SplineBucket *last, Vec4F32 color,
                                        Vec4F32 fill_color, float thickness);

root_function void dr_begin_path(void);
root_function void dr_move_to(Vec2F32 p);
root_function void dr_line_to(Vec2F32 p);
root_function void dr_bezier_to(Vec2F32 cp1, Vec2F32 cp2, Vec2F32 p);
root_function void dr_close_path(void);
root_function void dr_fill(Vec4F32 color);
root_function void dr_stroke_style(Vec4F32 color, float thickness);
root_function void dr_blur(Rng2F32 dst, Rng2F32 src, R_Handle tex, f32 blur_size);

root_function Vec2F32     dr_text2d(Vec2F32 pos, String8 text, float font_size,
                                    Vec4F32 fill_color, Vec4F32 stroke_color);
root_function R_PassList *dr_window_submit(R_Handle window);

root_function void dr_rings_init(void);
root_function b32  dr_submit_frame(R_Frame *frame);
root_function void dr_submit_quit(void);
root_function b32  dr_pop_event(DR_Event *event_out);
root_function b32  dr_tick(void);
