#include "sw_render.h"

/* NOTE(yago.aispuro): Redirect stb_image allocator to OS virtual memory (no stdlib malloc) */
static void *_stbi_alloc(usize sz)
{
	void *p = os_mem_reserve(0, sz + sizeof(usize));
	if (!p) return 0;
	os_mem_commit(p, sz + sizeof(usize));
	*(usize *)p = sz;
	return (u8 *)p + sizeof(usize);
}
static void *_stbi_realloc_sized(void *p, usize old_sz, usize new_sz)
{
	void *n = _stbi_alloc(new_sz);
	if (n && p) mem_copy(n, p, old_sz < new_sz ? old_sz : new_sz);
	if (p)
	{
		usize *hdr = (usize *)((u8 *)p - sizeof(usize));
		os_mem_release(hdr, *hdr + sizeof(usize));
	}
	return n;
}
static void _stbi_free(void *p)
{
	if (!p) return;
	usize *hdr = (usize *)((u8 *)p - sizeof(usize));
	os_mem_release(hdr, *hdr + sizeof(usize));
}

#define STBI_MALLOC(sz)              _stbi_alloc((usize)(sz))
#define STBI_REALLOC_SIZED(p,os,ns)  _stbi_realloc_sized((p),(usize)(os),(usize)(ns))
#define STBI_FREE(p)                 _stbi_free(p)
#define STBI_NO_STDIO
#define STBI_ASSERT(x)               assert(x)
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#define STB_IMAGE_IMPLEMENTATION
#include "../../third_party/stb/stb_image.h"

static u8 *
_r_sw_tex_pixels(R_SW_Tex2D *tex)
{
	return (u8 *)(tex + 1);
}

static R_SW_Tex2D *
_r_sw_tex_from_handle(R_Handle h)
{
	return (R_SW_Tex2D *)(usize)h.v;
}

static u32
_r_sw_bpp(enum R_Tex2DFormat fmt)
{
	switch (fmt)
	{
	case R_Tex2DFormat_R8:    return 1;
	case R_Tex2DFormat_RG8:   return 2;
	case R_Tex2DFormat_RGBA8: return 4;
	default: return 0;
	}
}

r_hook R_Handle
r_tex2d_alloc(enum R_ResourceKind kind, Vec2S32 size, enum R_Tex2DFormat format, void *data)
{
	u32   bpp   = _r_sw_bpp(format);
	usize psz   = (usize)size.x * (usize)size.y * bpp;
	usize total = sizeof(R_SW_Tex2D) + psz;
	void *mem   = os_mem_reserve(0, total);
	if (!mem) return r_handle_zero();
	os_mem_commit(mem, total);

	R_SW_Tex2D *tex = (R_SW_Tex2D *)mem;
	tex->size   = size;
	tex->kind   = kind;
	tex->format = format;
	if (data) mem_copy(_r_sw_tex_pixels(tex), data, psz);

	R_Handle h;
	h.v = (u64)(usize)tex;
	return h;
}

r_hook void
r_tex2d_release(R_Handle texture)
{
	R_SW_Tex2D *tex = _r_sw_tex_from_handle(texture);
	if (!tex) return;
	usize total = sizeof(R_SW_Tex2D) + (usize)tex->size.x * tex->size.y * _r_sw_bpp(tex->format);
	os_mem_release(tex, total);
}

r_hook enum R_ResourceKind
r_kind_from_tex2d(R_Handle texture)
{
	R_SW_Tex2D *tex = _r_sw_tex_from_handle(texture);
	return tex ? tex->kind : R_ResourceKind_Nil;
}

r_hook Vec2S32
r_size_from_tex2d(R_Handle texture)
{
	R_SW_Tex2D *tex = _r_sw_tex_from_handle(texture);
	return tex ? tex->size : v2s32(0, 0);
}

r_hook enum R_Tex2DFormat
r_format_from_tex2d(R_Handle texture)
{
	R_SW_Tex2D *tex = _r_sw_tex_from_handle(texture);
	return tex ? tex->format : R_Tex2DFormat_R8;
}

r_hook void
r_fill_tex2d_region(R_Handle texture, Rng2S32 subrect, void *data)
{
	R_SW_Tex2D *tex = _r_sw_tex_from_handle(texture);
	if (!tex || !data) return;
	u32  bpp   = _r_sw_bpp(tex->format);
	u8  *pixels = _r_sw_tex_pixels(tex);
	i32  src_w  = subrect.max.x - subrect.min.x;
	i32  src_h  = subrect.max.y - subrect.min.y;
	u8  *src    = (u8 *)data;
	for (i32 y = 0; y < src_h; y++)
	{
		i32 dy = subrect.min.y + y;
		if (dy < 0 || dy >= tex->size.y) continue;
		u8 *dst_row = pixels + ((usize)dy * tex->size.x + subrect.min.x) * bpp;
		mem_copy(dst_row, src + (usize)y * src_w * bpp, (usize)src_w * bpp);
	}
}

r_hook R_Handle
r_tex2d_load_from_file(Arena *scratch, String8 path)
{
	(void)scratch;

	Temp_Arena ta = get_scratch();
	char *cpath   = (char *)_arena_push(ta.arena, path.size + 1, 1, 1);
	mem_copy(cpath, path.str, path.size);
	cpath[path.size] = '\0';
	OS_File file = os_file_open(cpath);
	release_scratch(ta);

	if (file.value == 0) return r_handle_zero();

	u64   file_sz = os_file_size(file);
	if (file_sz == 0 || file_sz > mb(128)) { os_file_close(file); return r_handle_zero(); }

	void *buf = os_mem_reserve(0, (usize)file_sz);
	os_mem_commit(buf, (usize)file_sz);
	os_file_read_at(file, 0, file_sz, buf);
	os_file_close(file);

	int w, h, channels;
	stbi_uc *img = stbi_load_from_memory((stbi_uc *)buf, (int)file_sz, &w, &h, &channels, 4);
	os_mem_release(buf, (usize)file_sz);
	if (!img) return r_handle_zero();

	R_Handle handle = r_tex2d_alloc(R_ResourceKind_Static, v2s32(w, h), R_Tex2DFormat_RGBA8, img);
	stbi_image_free(img);
	return handle;
}

static Vec4F32
_r_sw_tex_sample_rgba8(R_SW_Tex2D *tex, float u, float v, b32 nearest)
{
	if (u < 0.f) u = 0.f; if (u > 1.f) u = 1.f;
	if (v < 0.f) v = 0.f; if (v > 1.f) v = 1.f;

	if (nearest)
	{
		i32 tx = (i32)(u * (float)(tex->size.x - 1) + 0.5f);
		i32 ty = (i32)(v * (float)(tex->size.y - 1) + 0.5f);
		if (tx >= tex->size.x) tx = tex->size.x - 1;
		if (ty >= tex->size.y) ty = tex->size.y - 1;
		u8 *p = _r_sw_tex_pixels(tex) + ((usize)ty * tex->size.x + tx) * 4;
		return v4f(p[0]/255.f, p[1]/255.f, p[2]/255.f, p[3]/255.f);
	}
	else
	{
		float px_f = u * (float)(tex->size.x - 1);
		float py_f = v * (float)(tex->size.y - 1);
		i32 tx0 = (i32)px_f, ty0 = (i32)py_f;
		i32 tx1 = tx0 + 1,  ty1 = ty0 + 1;
		if (tx1 >= tex->size.x) tx1 = tex->size.x - 1;
		if (ty1 >= tex->size.y) ty1 = tex->size.y - 1;
		float bfx = px_f - (float)tx0;
		float bfy = py_f - (float)ty0;

		u8 *p00 = _r_sw_tex_pixels(tex) + ((usize)ty0 * tex->size.x + tx0) * 4;
		u8 *p10 = _r_sw_tex_pixels(tex) + ((usize)ty0 * tex->size.x + tx1) * 4;
		u8 *p01 = _r_sw_tex_pixels(tex) + ((usize)ty1 * tex->size.x + tx0) * 4;
		u8 *p11 = _r_sw_tex_pixels(tex) + ((usize)ty1 * tex->size.x + tx1) * 4;

		Vec4F32 c;
		for (i32 ch = 0; ch < 4; ch++)
		{
			float t0 = p00[ch] + (p10[ch] - p00[ch]) * bfx;
			float t1 = p01[ch] + (p11[ch] - p01[ch]) * bfx;
			((float *)&c)[ch] = (t0 + (t1 - t0) * bfy) / 255.f;
		}
		return c;
	}
}

internal_function float
_r_sw_sqrt(float x)
{
	if (x <= 0.0f) return 0.0f;
	union { float f; u32 i; } u;
	u.f = x;
	u.i = (1 << 29) + (u.i >> 1) - (1 << 22);
	u.f = 0.5f * (u.f + x / u.f);
	u.f = 0.5f * (u.f + x / u.f);
	return u.f;
}

internal_function f32
_r_sw_expf_neg(f32 x)
{
	// NOTE(user): fast e^(-x) for x >= 0, no math.h required.
	// Range reduction: x = n*ln2 + r, then e^(-x) = e^(-r) / 2^n.
	// Degree-4 poly for e^(-r) on [0,ln2]; exponent shift for 2^(-n).
	if (x <= 0.f) return 1.f;
	if (x > 88.f) return 0.f;
	f32 ln2_inv = 1.4426950408f;
	f32 ln2     = 0.6931471806f;
	u32 n = (u32)(x * ln2_inv);
	f32 r = x - (f32)n * ln2;
	f32 p = 1.f + r * (-1.f + r * (0.5f + r * (-0.16666667f + r * 0.041666667f)));
	// NOTE(user): clamp to 1 to guard against poly slightly exceeding 1.0 near r=0
	if (p > 1.f) p = 1.f;
	union { f32 f; u32 i; } u;
	u.f = p;
	u32 exp_field = (u.i >> 23) & 0xFFu;
	if (n >= (u32)exp_field) return 0.f;
	u.i -= (n << 23);
	return u.f;
}

internal_function u32
_r_sw_pack_color(Vec4F32 c)
{
	u32 r = (u32)(c.x * 255.f + 0.5f);
	u32 g = (u32)(c.y * 255.f + 0.5f);
	u32 b = (u32)(c.z * 255.f + 0.5f);
	if (r > 255) r = 255;
	if (g > 255) g = 255;
	if (b > 255) b = 255;
	return (r << 16) | (g << 8) | b;
}

internal_function void
_r_sw_blend_pixel(u32 *dst, u32 src_rgb, u32 src_a8, enum R_BlendMode mode, f32 coverage)
{
	u32 sa = (u32)(src_a8 * coverage + 0.5f);
	switch (mode) {
		case R_BlendMode_None: {
			*dst = src_rgb;
		} break;
		case R_BlendMode_Normal: {
			if (sa == 0) return;
			if (sa == 255) { *dst = src_rgb; return; }
			u32 inv = 255 - sa;
			u32 sr = (src_rgb >> 16) & 0xFF, sg = (src_rgb >> 8) & 0xFF, sb = src_rgb & 0xFF;
			u32 dr = (*dst  >> 16) & 0xFF, dg = (*dst  >> 8) & 0xFF, db = *dst  & 0xFF;
			*dst = (((sa*sr + inv*dr) / 255) << 16)
				 | (((sa*sg + inv*dg) / 255) <<  8)
				 |  ((sa*sb + inv*db) / 255);
		} break;
		case R_BlendMode_Premul: {
			u32 inv = 255 - sa;
			u32 sr = (src_rgb >> 16) & 0xFF, sg = (src_rgb >> 8) & 0xFF, sb = src_rgb & 0xFF;
			u32 dr = (*dst  >> 16) & 0xFF, dg = (*dst  >> 8) & 0xFF, db = *dst  & 0xFF;
			u32 rr = sr + (inv*dr) / 255; if (rr > 255) rr = 255;
			u32 gg = sg + (inv*dg) / 255; if (gg > 255) gg = 255;
			u32 bb = sb + (inv*db) / 255; if (bb > 255) bb = 255;
			*dst = (rr << 16) | (gg << 8) | bb;
		} break;
		case R_BlendMode_Additive: {
			u32 sr = (src_rgb >> 16) & 0xFF, sg = (src_rgb >> 8) & 0xFF, sb = src_rgb & 0xFF;
			u32 dr = (*dst  >> 16) & 0xFF, dg = (*dst  >> 8) & 0xFF, db = *dst  & 0xFF;
			u32 rr = dr + (sa*sr) / 255; if (rr > 255) rr = 255;
			u32 gg = dg + (sa*sg) / 255; if (gg > 255) gg = 255;
			u32 bb = db + (sa*sb) / 255; if (bb > 255) bb = 255;
			*dst = (rr << 16) | (gg << 8) | bb;
		} break;
		case R_BlendMode_Multiply: {
			u32 sr = (src_rgb >> 16) & 0xFF, sg = (src_rgb >> 8) & 0xFF, sb = src_rgb & 0xFF;
			u32 dr = (*dst  >> 16) & 0xFF, dg = (*dst  >> 8) & 0xFF, db = *dst  & 0xFF;
			*dst = (((sr*dr) / 255) << 16) | (((sg*dg) / 255) << 8) | ((sb*db) / 255);
		} break;
		default: break;
	}
}

internal_function R_SW_Xform2D
_r_sw_xform_from_params(R_BatchGroup2DParams *params)
{
	/* NOTE(yago.aispuro): del xform solo se aplica traslacion y escala. Mat3x3F32 es row-major con
	 * el vector como columna, asi que la traslacion vive en la ultima columna */
	R_SW_Xform2D result;
	result.scale_x     = 1.f;
	result.scale_y     = 1.f;
	result.offset_x    = 0.f;
	result.offset_y    = 0.f;
	result.alpha_scale = 1.f;
	if (params != 0)
	{
		result.scale_x     = params->xform.v[0][0];
		result.scale_y     = params->xform.v[1][1];
		result.offset_x    = params->xform.v[0][2];
		result.offset_y    = params->xform.v[1][2];
		result.alpha_scale = 1.f - params->transparency;
	}
	if (result.alpha_scale < 0.f) result.alpha_scale = 0.f;
	if (result.alpha_scale > 1.f) result.alpha_scale = 1.f;
	/* NOTE(yago.aispuro): con escala no uniforme el radio y el grosor no tienen un valor correcto
	 * unico, la media es la aproximacion razonable */
	result.scale_avg = (result.scale_x + result.scale_y) * 0.5f;
	return result;
}

internal_function Vec2F32
_r_sw_xform_apply(R_SW_Xform2D xform, Vec2F32 point)
{
	return v2f(point.x * xform.scale_x + xform.offset_x,
	           point.y * xform.scale_y + xform.offset_y);
}

internal_function void
_r_sw_rasterize_rect(R_SW_Window *win, R_Rect2DInst *inst,
                     R_BatchGroup2DParams *params,
                     Rng2F32 clip, enum R_BlendMode blend_mode)
{
	R_SW_Xform2D xform = _r_sw_xform_from_params(params);
	f32 alpha_scale = xform.alpha_scale;
	if (alpha_scale <= 0.f) return;

	Vec2F32 dst_min = _r_sw_xform_apply(xform, inst->dst.min);
	Vec2F32 dst_max = _r_sw_xform_apply(xform, inst->dst.max);
	float min_x = dst_min.x;
	float min_y = dst_min.y;
	float max_x = dst_max.x;
	float max_y = dst_max.y;

	i32 x0 = (i32)floorf(min_x), y0 = (i32)floorf(min_y);
	i32 x1 = (i32)ceilf(max_x),  y1 = (i32)ceilf(max_y);
	if (x0 < (i32)clip.min.x) x0 = (i32)clip.min.x;
	if (y0 < (i32)clip.min.y) y0 = (i32)clip.min.y;
	if (x1 > (i32)clip.max.x) x1 = (i32)clip.max.x;
	if (y1 > (i32)clip.max.y) y1 = (i32)clip.max.y;
	if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
	if (x1 > (i32)win->width)  x1 = (i32)win->width;
	if (y1 > (i32)win->height) y1 = (i32)win->height;
	if (x0 >= x1 || y0 >= y1) return;

	float dst_w = max_x - min_x;
	float dst_h = max_y - min_y;
	if (dst_w <= 0.f || dst_h <= 0.f) return;
	float inv_dst_w = 1.f / dst_w;
	float inv_dst_h = 1.f / dst_h;

	float su0 = inst->src.min.x, sv0 = inst->src.min.y;
	float sdu = inst->src.max.x - su0;
	float sdv = inst->src.max.y - sv0;

	R_SW_Tex2D *tex = 0;
	if (!inst->white_texture_override && params != 0 && params->tex.v != 0)
		tex = _r_sw_tex_from_handle(params->tex);

	b32 nearest = (params == 0 || params->tex_sample_kind == R_TexSampleKind_Nearest);

	/* NOTE(yago.aispuro): indices de corner_radii y colors: 0=arriba-izq, 1=arriba-der,
	 * 2=abajo-izq, 3=abajo-der */
	float half_w = dst_w * 0.5f;
	float half_h = dst_h * 0.5f;
	float center_x = min_x + half_w;
	float center_y = min_y + half_h;

	float max_radius = half_w < half_h ? half_w : half_h;
	float r_tl = inst->corner_radii[0] * xform.scale_avg;
	float r_tr = inst->corner_radii[1] * xform.scale_avg;
	float r_bl = inst->corner_radii[2] * xform.scale_avg;
	float r_br = inst->corner_radii[3] * xform.scale_avg;
	if (r_tl > max_radius) r_tl = max_radius;
	if (r_tr > max_radius) r_tr = max_radius;
	if (r_bl > max_radius) r_bl = max_radius;
	if (r_br > max_radius) r_br = max_radius;

	float border_thickness = inst->border_thickness * xform.scale_avg;

	for (i32 y = y0; y < y1; y++)
	{
		float fy = ((float)y + 0.5f - min_y) * inv_dst_h;
		u32 *row = win->pixels + y * win->width;

		for (i32 x = x0; x < x1; x++)
		{
			float fx = ((float)x + 0.5f - min_x) * inv_dst_w;

			/* SDF de rounded box: da AA en los cuatro lados y las cuatro esquinas, y permite
			   sacar el borde restando la misma figura contraida */
			float px = (float)x + 0.5f;
			float py = (float)y + 0.5f;

			float rel_x = px - center_x;
			float rel_y = py - center_y;
			float radius = rel_x < 0.f ? (rel_y < 0.f ? r_tl : r_bl)
			                           : (rel_y < 0.f ? r_tr : r_br);

			float qx = (rel_x < 0.f ? -rel_x : rel_x) - (half_w - radius);
			float qy = (rel_y < 0.f ? -rel_y : rel_y) - (half_h - radius);
			float qx_pos = qx > 0.f ? qx : 0.f;
			float qy_pos = qy > 0.f ? qy : 0.f;
			float outside = sqrtf(qx_pos*qx_pos + qy_pos*qy_pos);
			float inside  = qx > qy ? qx : qy;
			if (inside > 0.f) inside = 0.f;
			float dist = outside + inside - radius;

			f32 coverage = 0.5f - dist;
			if (coverage <= 0.f) continue;
			if (coverage > 1.f) coverage = 1.f;

			if (border_thickness > 0.f)
			{
				float inner = 0.5f - (dist + border_thickness);
				if (inner > 1.f) inner = 1.f;
				if (inner > 0.f) coverage -= inner;
				if (coverage <= 0.f) continue;
			}

			float w00 = (1.f-fx)*(1.f-fy), w10 = fx*(1.f-fy);
			float w01 = (1.f-fx)*fy,       w11 = fx*fy;
			Vec4F32 tl = inst->colors[0], tr = inst->colors[1];
			Vec4F32 bl = inst->colors[2], br = inst->colors[3];
			Vec4F32 color;
			color.x = tl.x*w00 + tr.x*w10 + bl.x*w01 + br.x*w11;
			color.y = tl.y*w00 + tr.y*w10 + bl.y*w01 + br.y*w11;
			color.z = tl.z*w00 + tr.z*w10 + bl.z*w01 + br.z*w11;
			color.w = tl.w*w00 + tr.w*w10 + bl.w*w01 + br.w*w11;

			if (tex != 0)
			{
				float u = su0 + sdu * fx;
				float v = sv0 + sdv * fy;
				Vec4F32 tc = _r_sw_tex_sample_rgba8(tex, u, v, nearest);
				color.x *= tc.x; color.y *= tc.y;
				color.z *= tc.z; color.w *= tc.w;
			}

			u32 rgb = _r_sw_pack_color(color);
			u32 a8  = (u32)(color.w * alpha_scale * 255.f + 0.5f);
			if (a8 > 255) a8 = 255;
			_r_sw_blend_pixel(row + x, rgb, a8, blend_mode, coverage);
		}
	}
}

internal_function float
_r_sw_fabs(float x)
{
	return x < 0.f ? -x : x;
}

internal_function void
_r_sw_wu_line(R_SW_StrokeTarget *target,
              f32 fx0, f32 fy0, f32 fx1, f32 fy1,
              f32 half_f)
{
	f32 dx = fx1 - fx0, dy = fy1 - fy0;
	b32 steep = (_r_sw_fabs(dy) > _r_sw_fabs(dx));

	if (steep) {
		f32 tmp = fx0; fx0 = fy0; fy0 = tmp;
		tmp = fx1; fx1 = fy1; fy1 = tmp;
		dx = fx1 - fx0; dy = fy1 - fy0;
	}
	if (fx0 > fx1) {
		f32 tmp = fx0; fx0 = fx1; fx1 = tmp;
		tmp = fy0; fy0 = fy1; fy1 = tmp;
		dx = fx1 - fx0; dy = fy1 - fy0;
	}
	if (_r_sw_fabs(dx) < 0.001f) return;

	f32 gradient = dy / dx;
	i32 x0 = (i32)fx0, x1 = (i32)fx1;
	f32 y_center = fy0 + gradient * ((f32)x0 - fx0);

	for (i32 x = x0; x <= x1; x++, y_center += gradient)
	{
		i32 py_lo = (i32)(y_center - half_f);
		i32 py_hi = (i32)(y_center + half_f) + 1;

		for (i32 py = py_lo; py <= py_hi; py++)
		{
			f32 y_min = y_center - half_f;
			f32 y_max = y_center + half_f;
			f32 cov = min(1.f, max(0.f,
				min((f32)(py + 1), y_max) - max((f32)py, y_min)));
			if (cov <= 0.f) continue;

			i32 px = steep ? py : x;
			i32 ppy = steep ? x : py;
			if (px >= target->clip_x0 && px < target->clip_x1 &&
				ppy >= target->clip_y0 && ppy < target->clip_y1)
			{
				if (target->fb_pixels)
				{
					_r_sw_blend_pixel(target->fb_pixels + ppy * target->fb_stride + px,
									  target->fb_rgb, target->fb_a8, target->fb_mode, cov);
				}
				else
				{
					u8 val = (u8)(cov * 127.f + 0.5f);
					u8 *dst = target->atlas + (((u32)target->atlas_oy + (u32)ppy) * target->atlas_stride
							  + (u32)target->atlas_ox + (u32)px) * 2 + 1;
					if (val > *dst) *dst = val;
				}
			}
		}
	}
}

internal_function void
_r_sw_rasterize_bezier3(R_SW_Window *win, R_GizmoInst *inst, R_BatchGroup2DParams *params,
                        Rng2F32 clip, enum R_BlendMode blend_mode)
{
	R_SW_Xform2D xform = _r_sw_xform_from_params(params);
	if (xform.alpha_scale <= 0.f) return;

	Vec2F32 q0 = _r_sw_xform_apply(xform, inst->p0);
	Vec2F32 q1 = _r_sw_xform_apply(xform, inst->p1);
	Vec2F32 q2 = _r_sw_xform_apply(xform, inst->p2);
	Vec2F32 q3 = _r_sw_xform_apply(xform, inst->p3);

	Vec4F32 px = v4f(q0.x, q1.x, q2.x, q3.x);
	Vec4F32 py = v4f(q0.y, q1.y, q2.y, q3.y);

	Mat4x4F32 bernstein = {{{1.f, 0.f, 0.f, 0.f},
	                         {-3.f, 3.f, 0.f, 0.f},
	                         {3.f, -6.f, 3.f, 0.f},
	                         {-1.f, 3.f, -3.f, 1.f}}};

	Vec4F32 bx = mat4x4f_mul_v4f(bernstein, px);
	Vec4F32 by = mat4x4f_mul_v4f(bernstein, py);

	f32 half_f = inst->thickness * xform.scale_avg * 0.5f + 0.5f;
	i32 cx0 = (i32)clip.min.x, cy0 = (i32)clip.min.y;
	i32 cx1 = (i32)clip.max.x, cy1 = (i32)clip.max.y;

	R_SW_StrokeTarget target = {0};
	target.fb_pixels = win->pixels;
	target.fb_stride = win->width;
	target.fb_rgb    = _r_sw_pack_color(inst->color);
	target.fb_a8     = (u32)(inst->color.w * xform.alpha_scale * 255.f + 0.5f);
	target.fb_mode   = blend_mode;
	target.clip_x0 = cx0; target.clip_y0 = cy0;
	target.clip_x1 = cx1; target.clip_y1 = cy1;

	float d01 = _r_sw_fabs(q1.x - q0.x) + _r_sw_fabs(q1.y - q0.y);
	float d12 = _r_sw_fabs(q2.x - q1.x) + _r_sw_fabs(q2.y - q1.y);
	float d23 = _r_sw_fabs(q3.x - q2.x) + _r_sw_fabs(q3.y - q2.y);
	float polyline_len = d01 + d12 + d23;
	i32 steps = (i32)(polyline_len * 1.5f);
	if (steps < 64) steps = 64;
	if (steps > 8192) steps = 8192;
	float inv_steps = 1.f / (float)steps;

	f32 prev_x = bx.x;
	f32 prev_y = by.x;
	f32 last_x = q3.x, last_y = q3.y;

	for (i32 i = 1; i <= steps; i++)
	{
		float t = (float)i * inv_steps;
		float t2 = t * t;
		float t3 = t2 * t;
		f32 cur_x = bx.x + bx.y*t + bx.z*t2 + bx.w*t3;
		f32 cur_y = by.x + by.y*t + by.z*t2 + by.w*t3;
		if (_r_sw_fabs(cur_x - prev_x) + _r_sw_fabs(cur_y - prev_y) > 0.5f) {
			_r_sw_wu_line(&target, prev_x, prev_y, cur_x, cur_y, half_f);
			prev_x = cur_x;
			prev_y = cur_y;
		}
	}

	if (_r_sw_fabs(last_x - prev_x) + _r_sw_fabs(last_y - prev_y) > 0.001f)
		_r_sw_wu_line(&target, prev_x, prev_y, last_x, last_y, half_f);
}

internal_function void
_r_sw_stroke_bezier_segment(R_SW_StrokeTarget *target, Vec2F32 sp0, Vec2F32 sp1, Vec2F32 sp2, Vec2F32 sp3,
                            f32 half_f)
{
	Mat4x4F32 bernstein = {{{1.f, 0.f, 0.f, 0.f},
	                         {-3.f, 3.f, 0.f, 0.f},
	                         {3.f, -6.f, 3.f, 0.f},
	                         {-1.f, 3.f, -3.f, 1.f}}};
	Vec4F32 bx = mat4x4f_mul_v4f(bernstein, v4f(sp0.x, sp1.x, sp2.x, sp3.x));
	Vec4F32 by = mat4x4f_mul_v4f(bernstein, v4f(sp0.y, sp1.y, sp2.y, sp3.y));

	float d01 = _r_sw_fabs(sp1.x - sp0.x) + _r_sw_fabs(sp1.y - sp0.y);
	float d12 = _r_sw_fabs(sp2.x - sp1.x) + _r_sw_fabs(sp2.y - sp1.y);
	float d23 = _r_sw_fabs(sp3.x - sp2.x) + _r_sw_fabs(sp3.y - sp2.y);
	i32 steps = (i32)((d01 + d12 + d23) * 1.5f);
	if (steps < 64) steps = 64;
	if (steps > 8192) steps = 8192;
	float inv_steps = 1.f / (float)steps;

	f32 prev_x = bx.x;
	f32 prev_y = by.x;

	for (i32 i = 1; i <= steps; i++)
	{
		float t = (float)i * inv_steps;
		float t2 = t * t;
		float t3 = t2 * t;
		f32 cur_x = bx.x + bx.y*t + bx.z*t2 + bx.w*t3;
		f32 cur_y = by.x + by.y*t + by.z*t2 + by.w*t3;
		if (_r_sw_fabs(cur_x - prev_x) + _r_sw_fabs(cur_y - prev_y) > 0.5f) {
			_r_sw_wu_line(target, prev_x, prev_y, cur_x, cur_y, half_f);
			prev_x = cur_x;
			prev_y = cur_y;
		}
	}

	if (_r_sw_fabs(sp3.x - prev_x) + _r_sw_fabs(sp3.y - prev_y) > 0.001f)
		_r_sw_wu_line(target, prev_x, prev_y, sp3.x, sp3.y, half_f);
}

internal_function void
_r_sw_rasterize_spline(R_SW_Window *win, R_GizmoInst *inst, R_BatchGroup2DParams *params,
                       Rng2F32 clip, enum R_BlendMode blend_mode)
{
	R_SW_Xform2D xform = _r_sw_xform_from_params(params);
	if (xform.alpha_scale <= 0.f) return;

	f32  half_f       = inst->thickness * xform.scale_avg * 0.5f + 0.5f;
	u32  stroke_rgb   = _r_sw_pack_color(inst->color);
	u32  stroke_a8    = (u32)(inst->color.w * xform.alpha_scale * 255.f + 0.5f);
	u32  fill_rgb     = _r_sw_pack_color(inst->fill_color);
	u32  fill_a8      = (u32)(inst->fill_color.w * xform.alpha_scale * 255.f + 0.5f);
	i32 cx0 = (i32)clip.min.x, cy0 = (i32)clip.min.y;
	i32 cx1 = (i32)clip.max.x, cy1 = (i32)clip.max.y;
	i32 ww  = (i32)win->width,  wh  = (i32)win->height;

	Mat4x4F32 bernstein = {{{1.f, 0.f, 0.f, 0.f},
	                         {-3.f, 3.f, 0.f, 0.f},
	                         {3.f, -6.f, 3.f, 0.f},
	                         {-1.f, 3.f, -3.f, 1.f}}};

	if (cx0 < 0)  cx0 = 0;
	if (cy0 < 0)  cy0 = 0;
	if (cx1 > ww) cx1 = ww;
	if (cy1 > wh) cy1 = wh;

	if (fill_a8 >= 1)
	{
		Vec2F32 bounds_min = _r_sw_xform_apply(xform, inst->bounds.min);
		Vec2F32 bounds_max = _r_sw_xform_apply(xform, inst->bounds.max);
		i32 y_begin = (i32)bounds_min.y;
		i32 y_end   = (i32)bounds_max.y + 1;
		if (y_begin < cy0) y_begin = cy0;
		if (y_end   > cy1) y_end   = cy1;

		for (i32 y = y_begin; y < y_end; y++)
		{
			float hit_x[256];
			i32   hit_dir[256];
			u32   hit_count = 0;
			float fy = (float)y + 0.5f;

			for (SplineBucket *b = inst->spline_first; b != 0; b = b->next)
			{
				for (u32 si = 0; si < b->segment_count && hit_count < 256; si++)
				{
					Vec2F32 q0 = _r_sw_xform_apply(xform, b->points[3*si+0]);
					Vec2F32 q1 = _r_sw_xform_apply(xform, b->points[3*si+1]);
					Vec2F32 q2 = _r_sw_xform_apply(xform, b->points[3*si+2]);
					Vec2F32 q3 = _r_sw_xform_apply(xform, b->points[3*si+3]);

					Vec4F32 bx  = mat4x4f_mul_v4f(bernstein, v4f(q0.x, q1.x, q2.x, q3.x));
					Vec4F32 byv = mat4x4f_mul_v4f(bernstein, v4f(q0.y, q1.y, q2.y, q3.y));

					float split_t[4];
					u32   split_count = 0;
					split_t[split_count++] = 0.f;

					float dqa = 3.f * byv.w;
					float dqb = 2.f * byv.z;
					float dqc = byv.y;
					if (dqa > 1e-9f || dqa < -1e-9f)
					{
						float disc = dqb * dqb - 4.f * dqa * dqc;
						if (disc > 0.f)
						{
							float sq    = _r_sw_sqrt(disc);
							float inv2a = 0.5f / dqa;
							float te0   = (-dqb - sq) * inv2a;
							float te1   = (-dqb + sq) * inv2a;
							if (te0 > te1) { float tmp = te0; te0 = te1; te1 = tmp; }
							if (te0 > 0.f && te0 < 1.f) split_t[split_count++] = te0;
							if (te1 > 0.f && te1 < 1.f && te1 > split_t[split_count-1])
								split_t[split_count++] = te1;
						}
					}
					else if (dqb > 1e-9f || dqb < -1e-9f)
					{
						float te0 = -dqc / dqb;
						if (te0 > 0.f && te0 < 1.f) split_t[split_count++] = te0;
					}
					split_t[split_count++] = 1.f;

					for (u32 ai = 0; ai + 1 < split_count && hit_count < 256; ai++)
					{
						float ta = split_t[ai];
						float tb = split_t[ai + 1];
						float ya = ai == 0 ? q0.y
						         : byv.x + byv.y*ta + byv.z*ta*ta + byv.w*ta*ta*ta;
						float yb = ai + 2 == split_count ? q3.y
						         : byv.x + byv.y*tb + byv.z*tb*tb + byv.w*tb*tb*tb;
						if (ya == yb) continue;

						float y_lo = ya < yb ? ya : yb;
						float y_hi = ya < yb ? yb : ya;
						if (fy < y_lo || fy >= y_hi) continue;

						float lo = ta, hi = tb;
						for (i32 it = 0; it < 24; it++)
						{
							float tm = 0.5f * (lo + hi);
							float ym = byv.x + byv.y*tm + byv.z*tm*tm + byv.w*tm*tm*tm;
							if ((ym < fy) == (ya < yb)) lo = tm; else hi = tm;
						}
						float tr = 0.5f * (lo + hi);

						hit_x[hit_count]   = bx.x + bx.y*tr + bx.z*tr*tr + bx.w*tr*tr*tr;
						hit_dir[hit_count] = ya < yb ? 1 : -1;
						hit_count++;
					}
				}
				if (b == inst->spline_last) break;
			}

			for (u32 i = 1; i < hit_count; i++)
			{
				float key_x = hit_x[i];
				i32   key_d = hit_dir[i];
				u32 j = i;
				while (j > 0 && hit_x[j - 1] > key_x)
				{
					hit_x[j]   = hit_x[j - 1];
					hit_dir[j] = hit_dir[j - 1];
					j--;
				}
				hit_x[j]   = key_x;
				hit_dir[j] = key_d;
			}

			u32 *row = win->pixels + y * win->width;
			i32   winding    = 0;
			float span_start = 0.f;
			for (u32 i = 0; i < hit_count; i++)
			{
				i32 prev_winding = winding;
				winding += hit_dir[i];
				if (prev_winding == 0 && winding != 0) { span_start = hit_x[i]; continue; }
				if (prev_winding == 0 || winding != 0) continue;

				float xl = span_start;
				float xr = hit_x[i];
				i32 x_lo = (i32)floorf(xl);
				i32 x_hi = (i32)ceilf(xr);
				if (x_lo < cx0) x_lo = cx0;
				if (x_hi > cx1) x_hi = cx1;
				for (i32 x = x_lo; x < x_hi; x++)
				{
					f32 cov = min((f32)(x + 1), xr) - max((f32)x, xl);
					if (cov <= 0.f) continue;
					_r_sw_blend_pixel(row + x, fill_rgb, fill_a8, blend_mode, cov);
				}
			}
		}
	}

	if (stroke_a8 < 1) return;

	R_SW_StrokeTarget stroke_target = {0};
	stroke_target.fb_pixels = win->pixels;
	stroke_target.fb_stride = win->width;
	stroke_target.fb_rgb    = stroke_rgb;
	stroke_target.fb_a8     = stroke_a8;
	stroke_target.fb_mode   = blend_mode;
	stroke_target.clip_x0 = cx0; stroke_target.clip_y0 = cy0;
	stroke_target.clip_x1 = cx1; stroke_target.clip_y1 = cy1;

	for (SplineBucket *b = inst->spline_first; b != 0; b = b->next)
	{
		for (u32 si = 0; si < b->segment_count; si++)
		{
			_r_sw_stroke_bezier_segment(&stroke_target,
				_r_sw_xform_apply(xform, b->points[3*si+0]),
				_r_sw_xform_apply(xform, b->points[3*si+1]),
				_r_sw_xform_apply(xform, b->points[3*si+2]),
				_r_sw_xform_apply(xform, b->points[3*si+3]),
				half_f);
		}
		if (b == inst->spline_last) break;
	}
}

internal_function void
_r_sw_rasterize_gizmo(R_SW_Window *win, R_GizmoInst *inst, R_BatchGroup2DParams *params,
                      Rng2F32 clip, enum R_BlendMode blend_mode)
{
	if (inst->kind == R_GizmoKind_Bezier3)
	{
		_r_sw_rasterize_bezier3(win, inst, params, clip, blend_mode);
		return;
	}
	if (inst->kind == R_GizmoKind_Spline)
	{
		_r_sw_rasterize_spline(win, inst, params, clip, blend_mode);
		return;
	}
	if (inst->kind == R_GizmoKind_Glyph)
	{
		_r_sw_rasterize_glyph(win, inst, params, clip, blend_mode);
		return;
	}

	R_SW_Xform2D xform = _r_sw_xform_from_params(params);
	if (xform.alpha_scale <= 0.f) return;

	Vec2F32 q0 = _r_sw_xform_apply(xform, inst->p0);
	Vec2F32 q1 = _r_sw_xform_apply(xform, inst->p1);

	i32 cx0 = (i32)clip.min.x, cy0 = (i32)clip.min.y;
	i32 cx1 = (i32)clip.max.x, cy1 = (i32)clip.max.y;
	i32 ww  = (i32)win->width,  wh  = (i32)win->height;
	if (cx0 < 0)  cx0 = 0;
	if (cy0 < 0)  cy0 = 0;
	if (cx1 > ww) cx1 = ww;
	if (cy1 > wh) cy1 = wh;

	R_SW_StrokeTarget target = {0};
	target.fb_pixels = win->pixels;
	target.fb_stride = win->width;
	target.fb_rgb    = _r_sw_pack_color(inst->color);
	target.fb_a8     = (u32)(inst->color.w * xform.alpha_scale * 255.f + 0.5f);
	target.fb_mode   = blend_mode;
	target.clip_x0 = cx0; target.clip_y0 = cy0;
	target.clip_x1 = cx1; target.clip_y1 = cy1;

	f32 half_f = inst->thickness * xform.scale_avg * 0.5f + 0.5f;
	_r_sw_wu_line(&target, q0.x, q0.y, q1.x, q1.y, half_f);
}

internal_function void
_r_sw_rasterize_spline_to_atlas(u8 *atlas, u32 atlas_w, u32 ax, u32 ay,
                                 u32 glyph_w, u32 glyph_h,
                                 SplineBucket *first,
                                 f32 origin_x, f32 origin_y, f32 scale)
{
	Mat4x4F32 bernstein = {{{1.f, 0.f, 0.f, 0.f},
	                         {-3.f, 3.f, 0.f, 0.f},
	                         {3.f, -6.f, 3.f, 0.f},
	                         {-1.f, 3.f, -3.f, 1.f}}};

	/* Fill pass */
	for (i32 y = 0; y < (i32)glyph_h; y++)
	{
		float hit_x[256];
		i32   hit_dir[256];
		u32   hit_count = 0;
		float fy = (float)y + 0.5f;

		for (SplineBucket *b = first; b != 0; b = b->next)
		{
			for (u32 si = 0; si < b->segment_count && hit_count < 256; si++)
			{
				Vec2F32 q0 = b->points[3*si+0];
				Vec2F32 q1 = b->points[3*si+1];
				Vec2F32 q2 = b->points[3*si+2];
				Vec2F32 q3 = b->points[3*si+3];

				q0.x = (q0.x - origin_x) * scale;
				q0.y = (q0.y - origin_y) * scale;
				q1.x = (q1.x - origin_x) * scale;
				q1.y = (q1.y - origin_y) * scale;
				q2.x = (q2.x - origin_x) * scale;
				q2.y = (q2.y - origin_y) * scale;
				q3.x = (q3.x - origin_x) * scale;
				q3.y = (q3.y - origin_y) * scale;

				Vec4F32 bx  = mat4x4f_mul_v4f(bernstein, v4f(q0.x, q1.x, q2.x, q3.x));
				Vec4F32 byv = mat4x4f_mul_v4f(bernstein, v4f(q0.y, q1.y, q2.y, q3.y));

				float split_t[4];
				u32   split_count = 0;
				split_t[split_count++] = 0.f;

				float dqa = 3.f * byv.w;
				float dqb = 2.f * byv.z;
				float dqc = byv.y;
				if (dqa > 1e-9f || dqa < -1e-9f)
				{
					float disc = dqb * dqb - 4.f * dqa * dqc;
					if (disc > 0.f)
					{
						float sq    = _r_sw_sqrt(disc);
						float inv2a = 0.5f / dqa;
						float te0   = (-dqb - sq) * inv2a;
						float te1   = (-dqb + sq) * inv2a;
						if (te0 > te1) { float tmp = te0; te0 = te1; te1 = tmp; }
						if (te0 > 0.f && te0 < 1.f) split_t[split_count++] = te0;
						if (te1 > 0.f && te1 < 1.f && te1 > split_t[split_count-1])
							split_t[split_count++] = te1;
					}
				}
				else if (dqb > 1e-9f || dqb < -1e-9f)
				{
					float te0 = -dqc / dqb;
					if (te0 > 0.f && te0 < 1.f) split_t[split_count++] = te0;
				}
				split_t[split_count++] = 1.f;

				for (u32 ai = 0; ai + 1 < split_count && hit_count < 256; ai++)
				{
					float ta = split_t[ai];
					float tb = split_t[ai + 1];
					float ya = ai == 0 ? q0.y
					         : byv.x + byv.y*ta + byv.z*ta*ta + byv.w*ta*ta*ta;
					float yb = ai + 2 == split_count ? q3.y
					         : byv.x + byv.y*tb + byv.z*tb*tb + byv.w*tb*tb*tb;
					if (ya == yb) continue;

					float y_lo = ya < yb ? ya : yb;
					float y_hi = ya < yb ? yb : ya;
					if (fy < y_lo || fy >= y_hi) continue;

					float lo = ta, hi = tb;
					for (i32 it = 0; it < 24; it++)
					{
						float tm = 0.5f * (lo + hi);
						float ym = byv.x + byv.y*tm + byv.z*tm*tm + byv.w*tm*tm*tm;
						if ((ym < fy) == (ya < yb)) lo = tm; else hi = tm;
					}
					float tr = 0.5f * (lo + hi);

					hit_x[hit_count]   = bx.x + bx.y*tr + bx.z*tr*tr + bx.w*tr*tr*tr;
					hit_dir[hit_count] = ya < yb ? 1 : -1;
					hit_count++;
				}
			}
		}

		for (u32 i = 1; i < hit_count; i++)
		{
			float key_x = hit_x[i];
			i32   key_d = hit_dir[i];
			u32 j = i;
			while (j > 0 && hit_x[j - 1] > key_x)
			{
				hit_x[j]   = hit_x[j - 1];
				hit_dir[j] = hit_dir[j - 1];
				j--;
			}
			hit_x[j]   = key_x;
			hit_dir[j] = key_d;
		}

		i32   winding    = 0;
		float span_start = 0.f;
		for (u32 i = 0; i < hit_count; i++)
		{
			i32 prev_winding = winding;
			winding += hit_dir[i];
			if (prev_winding == 0 && winding != 0) { span_start = hit_x[i]; continue; }
			if (prev_winding == 0 || winding != 0) continue;

			float xl = span_start;
			float xr = hit_x[i];
			i32 x_lo = (i32)floorf(xl);
			i32 x_hi = (i32)ceilf(xr);
			if (x_lo < 0) x_lo = 0;
			if (x_hi > (i32)glyph_w) x_hi = (i32)glyph_w;
			for (i32 x = x_lo; x < x_hi; x++)
			{
				f32 cov = min((f32)(x + 1), xr) - max((f32)x, xl);
				if (cov <= 0.f) continue;
				u8 *dst = atlas + ((ay + y) * atlas_w + (ax + x)) * 2;
				u32 acc = (u32)*dst + (u32)(cov * 127.f + 0.5f);
				*dst = (u8)(acc > 127 ? 127 : acc);
			}
		}
	}

	/* Stroke pass — Wu line AA via atlas */
	R_SW_StrokeTarget stroke_target = {0};
	stroke_target.atlas        = atlas;
	stroke_target.atlas_stride = atlas_w;
	stroke_target.atlas_ox     = ax;
	stroke_target.atlas_oy     = ay;
	stroke_target.clip_x0 = 0; stroke_target.clip_y0 = 0;
	stroke_target.clip_x1 = (i32)glyph_w; stroke_target.clip_y1 = (i32)glyph_h;

	f32 half_f = 0.5f;
	for (SplineBucket *b = first; b != 0; b = b->next)
	{
		for (u32 si = 0; si < b->segment_count; si++)
		{
			Vec2F32 q0 = b->points[3*si+0];
			Vec2F32 q1 = b->points[3*si+1];
			Vec2F32 q2 = b->points[3*si+2];
			Vec2F32 q3 = b->points[3*si+3];
			q0.x = (q0.x - origin_x) * scale; q0.y = (q0.y - origin_y) * scale;
			q1.x = (q1.x - origin_x) * scale; q1.y = (q1.y - origin_y) * scale;
			q2.x = (q2.x - origin_x) * scale; q2.y = (q2.y - origin_y) * scale;
			q3.x = (q3.x - origin_x) * scale; q3.y = (q3.y - origin_y) * scale;
			_r_sw_stroke_bezier_segment(&stroke_target, q0, q1, q2, q3, half_f);
		}
	}
}

internal_function void
_r_sw_rasterize_glyph(R_SW_Window *win, R_GizmoInst *inst, R_BatchGroup2DParams *params,
                       Rng2F32 clip, enum R_BlendMode blend_mode)
{
	R_SW_Xform2D xform = _r_sw_xform_from_params(params);
	if (xform.alpha_scale <= 0.f) return;

	u32 codepoint = inst->glyph.codepoint;
	/* NOTE(yago.aispuro): el tamano escalado es la clave del slot de cache, asi que el glifo se
	 * rasteriza al tamano final en vez de escalar un bitmap */
	u32 size_slot = (u32)(inst->glyph.font_size * xform.scale_avg + 0.5f);
	u32 font_id   = inst->glyph.font_id;
	if (size_slot == 0) return;

	FNT_CachedGlyphInfo *entry = fnt_cache_find(codepoint, size_slot, font_id);

	if (entry == 0)
	{
		u32 glyph_idx = codepoint - FONT_GLYPH_ASCII_START;
		if (glyph_idx >= FONT_GLYPH_COUNT) return;
		struct FontGlyph *g = &g_font_glyphs[glyph_idx];
		if (g->first == 0) return;

#ifdef DEBUG
		os_con_write(S("[CACHE MISS] codepoint="));
		char buf[32];
		for (usize i = 0; i < 32; i++) buf[i] = '\0';
		buf[0] = (char)('0' + ((codepoint / 100) % 10));
		buf[1] = (char)('0' + ((codepoint / 10) % 10));
		buf[2] = (char)('0' + (codepoint % 10));
		buf[3] = ' ';
		buf[4] = 's';
		buf[5] = 'i';
		buf[6] = 'z';
		buf[7] = 'e';
		buf[8] = '=';
		buf[9] = (char)('0' + ((size_slot / 10) % 10));
		buf[10] = (char)('0' + (size_slot % 10));
		buf[11] = '\n';
		os_con_write(S(buf));
#endif

		f32 scale  = (f32)size_slot;
		u32 gw     = (u32)(g->advance_width * scale + 1.f);
		u32 gh     = (u32)(scale * 1.4f + 1.f);

		fnt_cache_lock();

		entry = fnt_cache_find(codepoint, size_slot, font_id);
		if (entry != 0) { fnt_cache_unlock(); }
		else
		{
			u32 ax, ay;
			if (!_fnt_atlas_alloc_unlocked(gw + 2, gh + 2, &ax, &ay))
			{ fnt_cache_unlock(); return; }
			ax++; ay++;

			u8 *atlas = _r_sw_tex_pixels((R_SW_Tex2D *)(usize)g_fnt_cache.atlas_tex.v);
			_r_sw_rasterize_spline_to_atlas(atlas, g_fnt_cache.atlas_w,
			                                 ax, ay, gw, gh,
			                                 g->first, 0.f, 0.f, scale);

			FNT_CachedGlyphInfo_Bucket *bucket = push_struct(g_fnt_cache.arena, FNT_CachedGlyphInfo_Bucket);
			entry = push_struct(g_fnt_cache.arena, FNT_CachedGlyphInfo);
			bucket->entries    = entry;
			bucket->count      = 1;
			bucket->free_first = 0;
			bucket->next       = 0;

			entry->codepoint  = codepoint;
			entry->size_slot  = size_slot;
			entry->font_id    = font_id;
			entry->rect       = (RectU16){ (u16)ax, (u16)ay, (u16)gw, (u16)gh };
			entry->origin_y   = 0;
			entry->occupied   = 1;
			entry->next_free  = 0;

			fnt_cache_push_bucket(bucket, bucket);
			fnt_cache_unlock();
		}
	}

	/* Blit from atlas with colors */
	u8  *atlas = _r_sw_tex_pixels((R_SW_Tex2D *)(usize)g_fnt_cache.atlas_tex.v);
	u32  atlas_w = g_fnt_cache.atlas_w;

	u32 fill_rgb  = _r_sw_pack_color(inst->fill_color);
	u32 fill_a8   = (u32)(inst->fill_color.w * xform.alpha_scale * 255.f + 0.5f);
	u32 cont_rgb  = _r_sw_pack_color(inst->color);
	u32 cont_a8   = (u32)(inst->color.w * xform.alpha_scale * 255.f + 0.5f);

	Vec2F32 dest = _r_sw_xform_apply(xform, inst->p0);
	i32 dest_x = (i32)(dest.x + 0.5f);
	i32 dest_y = (i32)(dest.y + 0.5f) + entry->origin_y;
	i32 cx0 = (i32)clip.min.x, cy0 = (i32)clip.min.y;
	i32 cx1 = (i32)clip.max.x, cy1 = (i32)clip.max.y;
	i32 ww  = (i32)win->width,  wh  = (i32)win->height;

	for (u32 dy = 0; dy < entry->rect.h; dy++)
	{
		i32 py = dest_y + (i32)dy;
		if (py < cy0 || py >= cy1 || py < 0 || py >= wh) continue;
		u32 *row = win->pixels + py * win->width;
		for (u32 dx = 0; dx < entry->rect.w; dx++)
		{
			i32 px = dest_x + (i32)dx;
			if (px < cx0 || px >= cx1 || px < 0 || px >= ww) continue;
			usize base = ((entry->rect.y + dy) * atlas_w + entry->rect.x + dx) * 2;
			u8 fill_byte   = atlas[base];
			u8 stroke_byte = atlas[base + 1];
			if (fill_byte   > 0) _r_sw_blend_pixel(row + px, fill_rgb, fill_a8, blend_mode, (f32)fill_byte   / 127.f);
			if (stroke_byte > 0) _r_sw_blend_pixel(row + px, cont_rgb, cont_a8, blend_mode, (f32)stroke_byte / 127.f);
		}
	}
}

global_variable u8   *g_r_sw_blur_buffer_a;
global_variable u8   *g_r_sw_blur_buffer_b;
global_variable usize g_r_sw_blur_buffer_reserved;
global_variable usize g_r_sw_blur_buffer_committed;

internal_function i32
_r_sw_box_radius_from_sigma(f32 sigma)
{
	/* NOTE(yago.aispuro): la varianza de una caja de radio r es (r*r + r)/3, tres pasadas suman
	 * r*r + r; despejando r contra sigma*sigma sale esta raiz */
	if (sigma <= 0.f) return 0;
	f32 radius_float = 0.5f * (_r_sw_sqrt(1.f + 4.f * sigma * sigma) - 1.f);
	i32 radius = (i32)(radius_float + 0.5f);
	if (radius > r_sw_blur_max_radius) radius = r_sw_blur_max_radius;
	return radius;
}

internal_function void
_r_sw_box_blur_horizontal(u8 *restrict source, u8 *restrict destination,
                          i32 width, i32 stride, i32 radius,
                          usize row_first, usize row_opl)
{
	usize row_bytes     = (usize)stride * 4;
	usize padding_bytes = (usize)(stride - width) * 4;

	if (radius <= 0)
	{
		for (usize row = row_first; row < row_opl; row++)
			mem_copy(destination + row * row_bytes, source + row * row_bytes, row_bytes);
		return;
	}

	/* NOTE(yago.aispuro): (suma * reciprocal) >> 16 sustituye a la division por window_size. La
	 * cota es exacta: suma <= 255*w y reciprocal <= (65536+w)/w, luego el producto desplazado 16
	 * nunca pasa de 255 mientras w <= 257, que es lo que garantiza r_sw_blur_max_radius */
	u16 window_size = (u16)(2 * radius + 1);
	u16 reciprocal  = (u16)((1u << 16) / window_size + 1);

	for (usize row = row_first; row < row_opl; row++)
	{
		u8 *source_row      = source      + row * row_bytes;
		u8 *destination_row = destination + row * row_bytes;

		u16 accumulator[4] = {0};
		for (i32 offset = -radius; offset <= radius; offset++)
		{
			i32 sample_x = offset < 0 ? 0 : (offset >= width ? width - 1 : offset);
			for (i32 channel = 0; channel < 4; channel++)
				accumulator[channel] += source_row[sample_x * 4 + channel];
		}

		for (i32 x = 0; x < width; x++)
		{
			i32 leaving_x  = x - radius;
			i32 entering_x = x + radius + 1;
			if (leaving_x  < 0)      leaving_x  = 0;
			if (entering_x >= width) entering_x = width - 1;

			/* NOTE(yago.aispuro): entering - leaving promociona a int y puede ser negativo; al
			 * truncar a u16 el wraparound es el definido por el estandar y el valor real de la
			 * ventana nunca sale de [0, 65535], asi que el resultado es correcto */
			for (i32 channel = 0; channel < 4; channel++)
			{
				destination_row[x * 4 + channel] =
					(u8)(((u32)accumulator[channel] * reciprocal) >> 16);
				accumulator[channel] = (u16)(accumulator[channel]
				                             + source_row[entering_x * 4 + channel]
				                             - source_row[leaving_x  * 4 + channel]);
			}
		}

		if (padding_bytes != 0)
			mem_zero(destination_row + (usize)width * 4, padding_bytes);
	}
}

internal_function void
_r_sw_box_blur_vertical(u8 *restrict source, u8 *restrict destination,
                        i32 stride, i32 height, i32 radius,
                        usize column_first, usize column_opl)
{
	usize row_bytes = (usize)stride * 4;

	if (radius <= 0)
	{
		usize span = (column_opl - column_first) * 4;
		if (span == 0) return;
		for (i32 y = 0; y < height; y++)
			mem_copy(destination + (usize)y * row_bytes + column_first * 4,
			         source      + (usize)y * row_bytes + column_first * 4, span);
		return;
	}

	u16 window_size = (u16)(2 * radius + 1);
	u16 reciprocal  = (u16)((1u << 16) / window_size + 1);

	for (usize column = column_first; column < column_opl; column += r_sw_blur_column_block)
	{
		usize column_bytes = column * 4;
		u16   accumulator[r_sw_blur_column_block * 4] = {0};

		for (i32 offset = -radius; offset <= radius; offset++)
		{
			i32 sample_y = offset < 0 ? 0 : (offset >= height ? height - 1 : offset);
			u8 *sample_row = source + (usize)sample_y * row_bytes + column_bytes;
			for (i32 index = 0; index < r_sw_blur_column_block * 4; index++)
				accumulator[index] += sample_row[index];
		}

		for (i32 y = 0; y < height; y++)
		{
			i32 leaving_y  = y - radius;
			i32 entering_y = y + radius + 1;
			if (leaving_y  < 0)       leaving_y  = 0;
			if (entering_y >= height) entering_y = height - 1;

			u8 *destination_row = destination + (usize)y * row_bytes + column_bytes;
			u8 *leaving_row     = source + (usize)leaving_y  * row_bytes + column_bytes;
			u8 *entering_row    = source + (usize)entering_y * row_bytes + column_bytes;

			for (i32 index = 0; index < r_sw_blur_column_block * 4; index++)
			{
				destination_row[index] = (u8)(((u32)accumulator[index] * reciprocal) >> 16);
				accumulator[index] = (u16)(accumulator[index]
				                           + entering_row[index] - leaving_row[index]);
			}
		}
	}
}

internal_function void
_r_sw_rasterize_blur(R_SW_Window *win, R_PassParams_Blur *params,
                     Rng2F32 clip, enum R_BlendMode blend_mode)
{
	/* NOTE(yago.aispuro): esta funcion tiene barreras internas, asi que todo return temprano tiene
	 * que depender solo de datos identicos en todos los lanes. El recorte contra [clip], que si es
	 * por lane, no aparece hasta la fase de composicion, ya despues de la ultima barrera */
	R_SW_Tex2D *texture = _r_sw_tex_from_handle(params->tex);
	if (params->blur_size <= 0.f || texture == 0 ||
	    texture->format != R_Tex2DFormat_RGBA8 ||
	    g_r_sw_blur_buffer_a == 0)
		return;

	i32 viewport_width  = (i32)win->width;
	i32 viewport_height = (i32)win->height;

	i32 blur_x0 = (i32)params->dst.min.x, blur_y0 = (i32)params->dst.min.y;
	i32 blur_x1 = (i32)params->dst.max.x, blur_y1 = (i32)params->dst.max.y;
	if (blur_x0 < 0) blur_x0 = 0;
	if (blur_y0 < 0) blur_y0 = 0;
	if (blur_x1 > viewport_width)  blur_x1 = viewport_width;
	if (blur_y1 > viewport_height) blur_y1 = viewport_height;
	if (blur_x0 >= blur_x1 || blur_y0 >= blur_y1) return;

	i32 blur_width  = blur_x1 - blur_x0;
	i32 blur_height = blur_y1 - blur_y0;

	f32 destination_width  = params->dst.max.x - params->dst.min.x;
	f32 destination_height = params->dst.max.y - params->dst.min.y;
	f32 u_per_pixel = (params->src.max.x - params->src.min.x) / destination_width;
	f32 v_per_pixel = (params->src.max.y - params->src.min.y) / destination_height;
	f32 sigma_x = params->blur_size / (u_per_pixel * (f32)texture->size.x);
	f32 sigma_y = params->blur_size / (v_per_pixel * (f32)texture->size.y);

	/* NOTE(yago.aispuro): a media resolucion solo si la region es grande (el ahorro) y ademas
	 * sigma es lo bastante ancha como para que el remuestreo no se note (la calidad) */
	i32 downscale_log2 = 0;
	if ((i64)blur_width * (i64)blur_height * 4 > (i64)viewport_width * (i64)viewport_height &&
	    sigma_x >= 4.f && sigma_y >= 4.f)
		downscale_log2 = 1;
	i32 downscale = 1 << downscale_log2;

	i32 buffer_width  = (blur_width  + downscale - 1) >> downscale_log2;
	i32 buffer_height = (blur_height + downscale - 1) >> downscale_log2;
	i32 buffer_stride = (i32)align_forward_usize((usize)buffer_width, r_sw_blur_column_block);
	i32 radius_x = _r_sw_box_radius_from_sigma(sigma_x / (f32)downscale);
	i32 radius_y = _r_sw_box_radius_from_sigma(sigma_y / (f32)downscale);

	u8 *buffer_a = g_r_sw_blur_buffer_a;
	u8 *buffer_b = g_r_sw_blur_buffer_b;
	u8 *texture_pixels = _r_sw_tex_pixels(texture);

	/* NOTE(yago.aispuro): fase por filas. El remuestreo y las tres cajas horizontales solo tocan
	 * la fila que estan procesando, asi que un lane recorre su banda entera sin sincronizar */
	{
		usize row_first, row_opl;
		lane_range((usize)buffer_height, &row_first, &row_opl);

		for (usize buffer_y = row_first; buffer_y < row_opl; buffer_y++)
		{
			u8 *buffer_row = buffer_a + buffer_y * (usize)buffer_stride * 4;
			for (i32 buffer_x = 0; buffer_x < buffer_width; buffer_x++)
			{
				u32 sum_red = 0, sum_green = 0, sum_blue = 0, sum_alpha = 0;
				for (i32 sub_y = 0; sub_y < downscale; sub_y++)
				{
					i32 screen_y = blur_y0 + ((i32)buffer_y << downscale_log2) + sub_y;
					if (screen_y >= blur_y1) screen_y = blur_y1 - 1;
					f32 v = params->src.min.y +
					        ((f32)screen_y + 0.5f - params->dst.min.y) * v_per_pixel;
					i32 texel_y = (i32)(v * (f32)(texture->size.y - 1) + 0.5f);
					if (texel_y < 0) texel_y = 0;
					if (texel_y >= texture->size.y) texel_y = texture->size.y - 1;

					for (i32 sub_x = 0; sub_x < downscale; sub_x++)
					{
						i32 screen_x = blur_x0 + (buffer_x << downscale_log2) + sub_x;
						if (screen_x >= blur_x1) screen_x = blur_x1 - 1;
						f32 u = params->src.min.x +
						        ((f32)screen_x + 0.5f - params->dst.min.x) * u_per_pixel;
						i32 texel_x = (i32)(u * (f32)(texture->size.x - 1) + 0.5f);
						if (texel_x < 0) texel_x = 0;
						if (texel_x >= texture->size.x) texel_x = texture->size.x - 1;

						u8 *texel = texture_pixels +
						            ((usize)texel_y * texture->size.x + texel_x) * 4;
						sum_red   += texel[0];
						sum_green += texel[1];
						sum_blue  += texel[2];
						sum_alpha += texel[3];
					}
				}
				buffer_row[buffer_x * 4 + 0] = (u8)(sum_red   >> (2 * downscale_log2));
				buffer_row[buffer_x * 4 + 1] = (u8)(sum_green >> (2 * downscale_log2));
				buffer_row[buffer_x * 4 + 2] = (u8)(sum_blue  >> (2 * downscale_log2));
				buffer_row[buffer_x * 4 + 3] = (u8)(sum_alpha >> (2 * downscale_log2));
			}

			if (buffer_stride != buffer_width)
				mem_zero(buffer_row + (usize)buffer_width * 4,
				         (usize)(buffer_stride - buffer_width) * 4);
		}

		_r_sw_box_blur_horizontal(buffer_a, buffer_b, buffer_width, buffer_stride, radius_x,
		                          row_first, row_opl);
		_r_sw_box_blur_horizontal(buffer_b, buffer_a, buffer_width, buffer_stride, radius_x,
		                          row_first, row_opl);
		_r_sw_box_blur_horizontal(buffer_a, buffer_b, buffer_width, buffer_stride, radius_x,
		                          row_first, row_opl);
	}

	lane_sync();

	/* NOTE(yago.aispuro): fase por columnas. El reparto va en bloques de r_sw_blur_column_block
	 * sobre el stride ya alineado, de forma que ningun lane escribe en el bloque de otro */
	{
		usize block_first, block_opl;
		lane_range((usize)(buffer_stride / r_sw_blur_column_block), &block_first, &block_opl);
		usize column_first = block_first * r_sw_blur_column_block;
		usize column_opl   = block_opl   * r_sw_blur_column_block;

		_r_sw_box_blur_vertical(buffer_b, buffer_a, buffer_stride, buffer_height, radius_y,
		                        column_first, column_opl);
		_r_sw_box_blur_vertical(buffer_a, buffer_b, buffer_stride, buffer_height, radius_y,
		                        column_first, column_opl);
		_r_sw_box_blur_vertical(buffer_b, buffer_a, buffer_stride, buffer_height, radius_y,
		                        column_first, column_opl);
	}

	lane_sync();

	{
		i32 composite_x0 = blur_x0 > (i32)clip.min.x ? blur_x0 : (i32)clip.min.x;
		i32 composite_y0 = blur_y0 > (i32)clip.min.y ? blur_y0 : (i32)clip.min.y;
		i32 composite_x1 = blur_x1 < (i32)clip.max.x ? blur_x1 : (i32)clip.max.x;
		i32 composite_y1 = blur_y1 < (i32)clip.max.y ? blur_y1 : (i32)clip.max.y;

		for (i32 y = composite_y0; y < composite_y1; y++)
		{
			u32 *destination_row = win->pixels + (usize)y * win->width;
			for (i32 x = composite_x0; x < composite_x1; x++)
			{
				u8 blurred[4];
				if (downscale_log2 == 0)
				{
					u8 *source = buffer_a +
					             ((usize)(y - blur_y0) * buffer_stride + (usize)(x - blur_x0)) * 4;
					blurred[0] = source[0];
					blurred[1] = source[1];
					blurred[2] = source[2];
					blurred[3] = source[3];
				}
				else
				{
					i32 fixed_x = (((x - blur_x0) * 256 + 128) >> downscale_log2) - 128;
					i32 fixed_y = (((y - blur_y0) * 256 + 128) >> downscale_log2) - 128;
					if (fixed_x < 0) fixed_x = 0;
					if (fixed_y < 0) fixed_y = 0;

					i32 sample_x0 = fixed_x >> 8, weight_x = fixed_x & 255;
					i32 sample_y0 = fixed_y >> 8, weight_y = fixed_y & 255;
					i32 sample_x1 = sample_x0 + 1;
					i32 sample_y1 = sample_y0 + 1;
					if (sample_x0 >= buffer_width)  sample_x0 = buffer_width  - 1;
					if (sample_x1 >= buffer_width)  sample_x1 = buffer_width  - 1;
					if (sample_y0 >= buffer_height) sample_y0 = buffer_height - 1;
					if (sample_y1 >= buffer_height) sample_y1 = buffer_height - 1;

					u8 *top_left     = buffer_a + ((usize)sample_y0 * buffer_stride + sample_x0) * 4;
					u8 *top_right    = buffer_a + ((usize)sample_y0 * buffer_stride + sample_x1) * 4;
					u8 *bottom_left  = buffer_a + ((usize)sample_y1 * buffer_stride + sample_x0) * 4;
					u8 *bottom_right = buffer_a + ((usize)sample_y1 * buffer_stride + sample_x1) * 4;

					for (i32 channel = 0; channel < 4; channel++)
					{
						i32 top    = top_left[channel]    * (256 - weight_x) +
						             top_right[channel]   * weight_x;
						i32 bottom = bottom_left[channel] * (256 - weight_x) +
						             bottom_right[channel] * weight_x;
						blurred[channel] =
							(u8)((top * (256 - weight_y) + bottom * weight_y) >> 16);
					}
				}

				u32 packed_rgb = ((u32)blurred[0] << 16) | ((u32)blurred[1] << 8) | (u32)blurred[2];
				_r_sw_blend_pixel(destination_row + x, packed_rgb, blurred[3], blend_mode, 1.f);
			}
		}
	}

	lane_sync();
}

#ifdef VKDA_WIN
#endif
