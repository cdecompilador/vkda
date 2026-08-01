#pragma once

#include "render.h"
#include "../fnt/font.h"

struct R_SW_Tex2D
{
	Vec2S32             size;
	enum R_ResourceKind kind;
	enum R_Tex2DFormat  format;
	/* NOTE(yago.aispuro): pixel data follows immediately after struct in memory */
};
typedef struct R_SW_Tex2D R_SW_Tex2D;

struct R_SW_StrokeTarget
{
	i32  clip_x0, clip_y0, clip_x1, clip_y1;
	u32 *fb_pixels;
	u32  fb_stride;
	u32  fb_rgb;
	u32  fb_a8;
	enum R_BlendMode fb_mode;
	u8  *atlas;
	u32  atlas_stride;
	u32  atlas_ox;
	u32  atlas_oy;
};
typedef struct R_SW_StrokeTarget R_SW_StrokeTarget;

struct R_SW_Xform2D
{
	f32 scale_x;
	f32 scale_y;
	f32 offset_x;
	f32 offset_y;
	f32 scale_avg;
	f32 alpha_scale;
};
typedef struct R_SW_Xform2D R_SW_Xform2D;

internal_function R_SW_Xform2D _r_sw_xform_from_params(R_BatchGroup2DParams *params);
internal_function Vec2F32      _r_sw_xform_apply(R_SW_Xform2D xform, Vec2F32 point);

internal_function float _r_sw_sqrt(float x);
internal_function f32   _r_sw_expf_neg(f32 x);
internal_function float _r_sw_fabs(float x);
internal_function u32   _r_sw_pack_color(Vec4F32 c);
internal_function void  _r_sw_blend_pixel(u32 *dst, u32 src_rgb, u32 src_a8,
                                          enum R_BlendMode mode, f32 coverage);

internal_function void _r_sw_wu_line(R_SW_StrokeTarget *target,
                                     f32 fx0, f32 fy0, f32 fx1, f32 fy1, f32 half_f);
internal_function void _r_sw_stroke_bezier_segment(R_SW_StrokeTarget *target,
                                                   Vec2F32 sp0, Vec2F32 sp1,
                                                   Vec2F32 sp2, Vec2F32 sp3, f32 half_f);
internal_function void _r_sw_rasterize_spline_to_atlas(u8 *atlas, u32 atlas_w, u32 ax, u32 ay,
                                                       u32 glyph_w, u32 glyph_h,
                                                       SplineBucket *first,
                                                       f32 origin_x, f32 origin_y, f32 scale);

internal_function void _r_sw_rasterize_rect(R_SW_Window *win, R_Rect2DInst *inst,
                                            R_BatchGroup2DParams *params, Rng2F32 clip,
                                            enum R_BlendMode blend_mode);
internal_function void _r_sw_rasterize_bezier3(R_SW_Window *win, R_GizmoInst *inst,
                                               R_BatchGroup2DParams *params, Rng2F32 clip,
                                               enum R_BlendMode blend_mode);
internal_function void _r_sw_rasterize_spline(R_SW_Window *win, R_GizmoInst *inst,
                                              R_BatchGroup2DParams *params, Rng2F32 clip,
                                              enum R_BlendMode blend_mode);
internal_function void _r_sw_rasterize_glyph(R_SW_Window *win, R_GizmoInst *inst,
                                             R_BatchGroup2DParams *params, Rng2F32 clip,
                                             enum R_BlendMode blend_mode);
internal_function void _r_sw_rasterize_gizmo(R_SW_Window *win, R_GizmoInst *inst,
                                             R_BatchGroup2DParams *params, Rng2F32 clip,
                                             enum R_BlendMode blend_mode);
#define r_sw_blur_column_block 16
#define r_sw_blur_max_radius   128

internal_function i32   _r_sw_box_radius_from_sigma(f32 sigma);
internal_function void  _r_sw_box_blur_horizontal(u8 *restrict source, u8 *restrict destination,
                                                  i32 width, i32 stride, i32 radius,
                                                  usize row_first, usize row_opl);
internal_function void  _r_sw_box_blur_vertical(u8 *restrict source, u8 *restrict destination,
                                                i32 stride, i32 height, i32 radius,
                                                usize column_first, usize column_opl);
internal_function void _r_sw_rasterize_blur(R_SW_Window *win, R_PassParams_Blur *params,
                                            Rng2F32 clip, enum R_BlendMode blend_mode);
