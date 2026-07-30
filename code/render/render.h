#pragma once

#include "../base/base.h"
#include "../os/os.h"

/* NOTE(yago.aispuro): r_hook marca la API que cada backend (sw_render, win32_render, ...) tiene
 * que implementar */
#define r_hook root_function

enum R_Tex2DFormat
{
	R_Tex2DFormat_R8,
	R_Tex2DFormat_RG8,
	R_Tex2DFormat_RGBA8,
	R_Tex2DFormat_COUNT,
};
typedef enum R_Tex2DFormat R_Tex2DFormat;

enum R_ResourceKind
{
	R_ResourceKind_Nil,
	R_ResourceKind_Static,
	R_ResourceKind_Dynamic,
	R_ResourceKind_COUNT,
};
typedef enum R_ResourceKind R_ResourceKind;

enum R_TexSampleKind
{
	R_TexSampleKind_Nearest,
	R_TexSampleKind_Linear,
	R_TexSampleKind_COUNT,
};
typedef enum R_TexSampleKind R_TexSampleKind;

enum R_PassKind
{
	R_PassKind_UI,
	R_PassKind_Gizmo,
	R_PassKind_Blur,
	R_PassKind_COUNT,
};
typedef enum R_PassKind R_PassKind;

enum R_BlendMode
{
	R_BlendMode_None,
	R_BlendMode_Normal,
	R_BlendMode_Premul,
	R_BlendMode_Additive,
	R_BlendMode_Multiply,
	R_BlendMode_COUNT,
};
typedef enum R_BlendMode R_BlendMode;

enum R_GizmoKind
{
	R_GizmoKind_Line,
	R_GizmoKind_Bezier3,
	R_GizmoKind_Spline,
	R_GizmoKind_Glyph,
};
typedef enum R_GizmoKind R_GizmoKind;

struct R_Handle
{
	u64 v;
};
typedef struct R_Handle R_Handle;

struct R_Rect2DInst
{
	Rng2F32 dst;
	Rng2F32 src;
	Vec4F32 colors[4];
	float corner_radii[4];
	float border_thickness;
	b32   white_texture_override;
};
typedef struct R_Rect2DInst R_Rect2DInst;

struct SplineBucket
{
	struct SplineBucket *next;
	struct SplineBucket *prev;
	Vec2F32 *points;
	u32 segment_count;
	u32 segment_capacity;
};
typedef struct SplineBucket SplineBucket;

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
typedef struct R_GizmoInst R_GizmoInst;

struct R_Batch
{
	u8    *v;
	usize  byte_count;
	usize  byte_cap;
};
typedef struct R_Batch R_Batch;

struct R_BatchNode
{
	struct R_BatchNode *next;
	R_Batch             val;
};
typedef struct R_BatchNode R_BatchNode;

struct R_BatchList
{
	R_BatchNode *first;
	R_BatchNode *last;
	usize        batch_count;
	usize        total_inst_count;
	usize        bytes_per_inst;
};
typedef struct R_BatchList R_BatchList;

struct R_BatchGroup2DParams
{
	R_Handle tex;
	enum R_TexSampleKind tex_sample_kind;
	Mat3x3F32 xform;
	Rng2F32 clip;
	float transparency;
};
typedef struct R_BatchGroup2DParams R_BatchGroup2DParams;

struct R_BatchGroup2DNode
{
	struct R_BatchGroup2DNode *next;
	R_BatchGroup2DParams       params;
	R_BatchList                batches;
};
typedef struct R_BatchGroup2DNode R_BatchGroup2DNode;

struct R_BatchGroup2DList
{
	R_BatchGroup2DNode *first;
	R_BatchGroup2DNode *last;
	usize				count;
};
typedef struct R_BatchGroup2DList R_BatchGroup2DList;

struct R_PassParams_UI
{
	R_BatchGroup2DList groups;
};
typedef struct R_PassParams_UI R_PassParams_UI;

struct R_PassParams_Gizmo
{
	R_BatchGroup2DList groups;
};
typedef struct R_PassParams_Gizmo R_PassParams_Gizmo;

struct R_PassParams_Blur
{
	R_Handle tex;        /* source texture */
	Rng2F32  src;        /* UV source rect in texture (0..1) */
	Rng2F32  dst;        /* destination rect in screen pixels */
	f32      blur_size;  /* Gaussian sigma in texels */
};
typedef struct R_PassParams_Blur R_PassParams_Blur;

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
typedef struct R_Pass R_Pass;

struct R_PassNode
{
	struct R_PassNode *next;
	R_Pass             val;
};
typedef struct R_PassNode R_PassNode;

struct R_PassList
{
	R_PassNode *first;
	R_PassNode *last;
	usize       count;
};
typedef struct R_PassList R_PassList;

struct R_SW_Window
{
	u32  *pixels;
	usize pixels_reserved;
	u32   width;
	u32   height;
};
typedef struct R_SW_Window R_SW_Window;

#define R_FRAME_COUNT 3

struct R_Frame
{
	Arena      *arena;
	R_PassList *passes;
	R_SW_Window target;
};
typedef struct R_Frame R_Frame;

root_function R_Handle    r_handle_zero(void);
root_function b32         r_handle_match(R_Handle a, R_Handle b);
root_function R_BatchList r_batch_list_make(usize inst_size);
root_function void       *r_batch_list_push_inst(Arena *arena, R_BatchList *list,
                                                 usize batch_inst_cap);
root_function R_Pass     *r_pass_list_push(Arena *arena, R_PassList *list, enum R_PassKind kind);

root_function void      r_window_submit(R_Handle window, R_PassList *passes);
root_function Arena    *r_frame_arena(void);
root_function void      r_begin_frame(void);
root_function R_Frame  *r_end_frame(void);

/*
 * backend hooks
 */

r_hook R_Handle            r_tex2d_alloc(enum R_ResourceKind kind, Vec2S32 size,
                                         enum R_Tex2DFormat format, void *data);
r_hook void                r_tex2d_release(R_Handle texture);
r_hook enum R_ResourceKind r_kind_from_tex2d(R_Handle texture);
r_hook Vec2S32             r_size_from_tex2d(R_Handle texture);
r_hook enum R_Tex2DFormat  r_format_from_tex2d(R_Handle texture);
r_hook void                r_fill_tex2d_region(R_Handle texture, Rng2S32 subrect, void *data);
r_hook R_Handle            r_tex2d_load_from_file(Arena *scratch, String8 path);

r_hook R_Handle r_window_equip(Arena *arena);
r_hook void     r_window_unequip(R_Handle window);
r_hook void     r_window_resize_target(R_Handle window, R_Frame *frame);
r_hook void     r_frame_rasterize(R_Frame *frame);
r_hook void     r_window_present_frame(R_Handle window, R_Frame *frame);
