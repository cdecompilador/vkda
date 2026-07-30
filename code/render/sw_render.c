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

internal_function void
_r_sw_rasterize_rect(R_SW_Window *win, R_Rect2DInst *inst,
                     R_BatchGroup2DParams *params,
                     Rng2F32 clip, enum R_BlendMode blend_mode)
{
	i32 x0 = (i32)inst->dst.min.x, y0 = (i32)inst->dst.min.y;
	i32 x1 = (i32)inst->dst.max.x, y1 = (i32)inst->dst.max.y;
	if (x0 < (i32)clip.min.x) x0 = (i32)clip.min.x;
	if (y0 < (i32)clip.min.y) y0 = (i32)clip.min.y;
	if (x1 > (i32)clip.max.x) x1 = (i32)clip.max.x;
	if (y1 > (i32)clip.max.y) y1 = (i32)clip.max.y;
	if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0;
	if (x1 > (i32)win->width)  x1 = (i32)win->width;
	if (y1 > (i32)win->height) y1 = (i32)win->height;
	if (x0 >= x1 || y0 >= y1) return;

	float dst_w = inst->dst.max.x - inst->dst.min.x;
	float dst_h = inst->dst.max.y - inst->dst.min.y;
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

	float r_tl = inst->corner_radii[0];
	float r_tr = inst->corner_radii[1];
	float r_bl = inst->corner_radii[2];
	float r_br = inst->corner_radii[3];

	float min_x = inst->dst.min.x;
	float min_y = inst->dst.min.y;
	float max_x = inst->dst.max.x;
	float max_y = inst->dst.max.y;

	for (i32 y = y0; y < y1; y++)
	{
		float fy = ((float)y + 0.5f - min_y) * inv_dst_h;
		u32 *row = win->pixels + y * win->width;

		for (i32 x = x0; x < x1; x++)
		{
			float fx = ((float)x + 0.5f - min_x) * inv_dst_w;

			/* Check corner rounding with antialiasing */
			f32 coverage = 1.f;
			float px = (float)x + 0.5f;
			float py = (float)y + 0.5f;

			/* Top-left corner */
			if (px < min_x + r_tl && py < min_y + r_tl)
			{
				float dx = px - (min_x + r_tl);
				float dy = py - (min_y + r_tl);
				float dist = sqrtf(dx*dx + dy*dy);
				coverage = 1.f - (dist - r_tl);
				if (coverage < 0.001f) continue;
				if (coverage > 1.f) coverage = 1.f;
			}
			/* Top-right corner */
			else if (px > max_x - r_tr && py < min_y + r_tr)
			{
				float dx = px - (max_x - r_tr);
				float dy = py - (min_y + r_tr);
				float dist = sqrtf(dx*dx + dy*dy);
				coverage = 1.f - (dist - r_tr);
				if (coverage < 0.001f) continue;
				if (coverage > 1.f) coverage = 1.f;
			}
			/* Bottom-left corner */
			else if (px < min_x + r_bl && py > max_y - r_bl)
			{
				float dx = px - (min_x + r_bl);
				float dy = py - (max_y - r_bl);
				float dist = sqrtf(dx*dx + dy*dy);
				coverage = 1.f - (dist - r_bl);
				if (coverage < 0.001f) continue;
				if (coverage > 1.f) coverage = 1.f;
			}
			/* Bottom-right corner */
			else if (px > max_x - r_br && py > max_y - r_br)
			{
				float dx = px - (max_x - r_br);
				float dy = py - (max_y - r_br);
				float dist = sqrtf(dx*dx + dy*dy);
				coverage = 1.f - (dist - r_br);
				if (coverage < 0.001f) continue;
				if (coverage > 1.f) coverage = 1.f;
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
			u32 a8  = (u32)(color.w * 255.f + 0.5f);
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
_r_sw_rasterize_bezier3(R_SW_Window *win, R_GizmoInst *inst, Rng2F32 clip, enum R_BlendMode blend_mode)
{
	Vec4F32 px = v4f(inst->p0.x, inst->p1.x, inst->p2.x, inst->p3.x);
	Vec4F32 py = v4f(inst->p0.y, inst->p1.y, inst->p2.y, inst->p3.y);

	Mat4x4F32 bernstein = {{{1.f, 0.f, 0.f, 0.f},
	                         {-3.f, 3.f, 0.f, 0.f},
	                         {3.f, -6.f, 3.f, 0.f},
	                         {-1.f, 3.f, -3.f, 1.f}}};

	Vec4F32 bx = mat4x4f_mul_v4f(bernstein, px);
	Vec4F32 by = mat4x4f_mul_v4f(bernstein, py);

	f32 half_f = inst->thickness * 0.5f + 0.5f;
	i32 cx0 = (i32)clip.min.x, cy0 = (i32)clip.min.y;
	i32 cx1 = (i32)clip.max.x, cy1 = (i32)clip.max.y;

	R_SW_StrokeTarget target = {0};
	target.fb_pixels = win->pixels;
	target.fb_stride = win->width;
	target.fb_rgb    = _r_sw_pack_color(inst->color);
	target.fb_a8     = (u32)(inst->color.w * 255.f + 0.5f);
	target.fb_mode   = blend_mode;
	target.clip_x0 = cx0; target.clip_y0 = cy0;
	target.clip_x1 = cx1; target.clip_y1 = cy1;

	float d01 = _r_sw_fabs(inst->p1.x - inst->p0.x) + _r_sw_fabs(inst->p1.y - inst->p0.y);
	float d12 = _r_sw_fabs(inst->p2.x - inst->p1.x) + _r_sw_fabs(inst->p2.y - inst->p1.y);
	float d23 = _r_sw_fabs(inst->p3.x - inst->p2.x) + _r_sw_fabs(inst->p3.y - inst->p2.y);
	float polyline_len = d01 + d12 + d23;
	i32 steps = (i32)(polyline_len * 1.5f);
	if (steps < 64) steps = 64;
	if (steps > 8192) steps = 8192;
	float inv_steps = 1.f / (float)steps;

	f32 prev_x = bx.x;
	f32 prev_y = by.x;
	f32 last_x = inst->p3.x, last_y = inst->p3.y;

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
_r_sw_rasterize_spline(R_SW_Window *win, R_GizmoInst *inst, Rng2F32 clip, enum R_BlendMode blend_mode)
{
	f32  half_f       = inst->thickness * 0.5f + 0.5f;
	u32  stroke_rgb   = _r_sw_pack_color(inst->color);
	u32  stroke_a8    = (u32)(inst->color.w * 255.f + 0.5f);
	u32  fill_rgb     = _r_sw_pack_color(inst->fill_color);
	u32  fill_a8      = (u32)(inst->fill_color.w * 255.f + 0.5f);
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
		i32 y_begin = (i32)inst->bounds.min.y;
		i32 y_end   = (i32)inst->bounds.max.y + 1;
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
					Vec2F32 q0 = b->points[3*si+0];
					Vec2F32 q1 = b->points[3*si+1];
					Vec2F32 q2 = b->points[3*si+2];
					Vec2F32 q3 = b->points[3*si+3];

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
				b->points[3*si+0], b->points[3*si+1],
				b->points[3*si+2], b->points[3*si+3],
				half_f);
		}
		if (b == inst->spline_last) break;
	}
}

internal_function void
_r_sw_rasterize_gizmo(R_SW_Window *win, R_GizmoInst *inst, Rng2F32 clip, enum R_BlendMode blend_mode)
{
	if (inst->kind == R_GizmoKind_Bezier3)
	{
		_r_sw_rasterize_bezier3(win, inst, clip, blend_mode);
		return;
	}
	if (inst->kind == R_GizmoKind_Spline)
	{
		_r_sw_rasterize_spline(win, inst, clip, blend_mode);
		return;
	}
	if (inst->kind == R_GizmoKind_Glyph)
	{
		_r_sw_rasterize_glyph(win, inst, clip, blend_mode);
		return;
	}

	i32 x  = (i32)(inst->p0.x + 0.5f);
	i32 y  = (i32)(inst->p0.y + 0.5f);
	i32 x1 = (i32)(inst->p1.x + 0.5f);
	i32 y1 = (i32)(inst->p1.y + 0.5f);

	i32 cx0 = (i32)clip.min.x, cy0 = (i32)clip.min.y;
	i32 cx1 = (i32)clip.max.x, cy1 = (i32)clip.max.y;
	i32 ww  = (i32)win->width,  wh  = (i32)win->height;

	i32 dx = x1 - x, dy = y1 - y;
	i32 adx = dx < 0 ? -dx : dx;
	i32 ady = dy < 0 ? -dy : dy;
	i32 sx = dx > 0 ? 1 : -1;
	i32 sy = dy > 0 ? 1 : -1;
	i32 err = adx - ady;
	i32 half = (i32)(inst->thickness * 0.5f + 0.5f);
	u32 color = _r_sw_pack_color(inst->color);

	for (;;)
	{
		if (adx >= ady)
		{
			for (i32 t = -half; t <= half; t++)
			{
				i32 py = y + t;
				if (x >= 0 && x < ww && py >= 0 && py < wh &&
				    x >= cx0 && x < cx1 && py >= cy0 && py < cy1)
					win->pixels[py * win->width + x] = color;
			}
		}
		else
		{
			for (i32 t = -half; t <= half; t++)
			{
				i32 px = x + t;
				if (px >= 0 && px < ww && y >= 0 && y < wh &&
				    px >= cx0 && px < cx1 && y >= cy0 && y < cy1)
					win->pixels[y * win->width + px] = color;
			}
		}

		if (x == x1 && y == y1) break;
		i32 e2 = 2 * err;
		if (e2 > -ady) { err -= ady; x += sx; }
		if (e2 <  adx) { err += adx; y += sy; }
	}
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
_r_sw_rasterize_glyph(R_SW_Window *win, R_GizmoInst *inst, Rng2F32 clip,
                       enum R_BlendMode blend_mode)
{
	u32 codepoint = inst->glyph.codepoint;
	u32 size_slot = (u32)(inst->glyph.font_size + 0.5f);
	u32 font_id   = inst->glyph.font_id;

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
	u32 fill_a8   = (u32)(inst->fill_color.w * 255.f + 0.5f);
	u32 cont_rgb  = _r_sw_pack_color(inst->color);
	u32 cont_a8   = (u32)(inst->color.w * 255.f + 0.5f);

	i32 dest_x = (i32)(inst->p0.x + 0.5f);
	i32 dest_y = (i32)(inst->p0.y + 0.5f) + entry->origin_y;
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

internal_function void
_r_sw_rasterize_blur(R_SW_Window *win, R_PassParams_Blur *p,
                     Rng2F32 clip, enum R_BlendMode blend_mode)
{
	// NOTE(user): Gaussian-blurred texture blit. Each lane clips [dst] to its tile.
	// Alpha from the blurred texture sample drives blending via blend_mode.
	if (p->blur_size <= 0.f || p->tex.v == 0) return;

	R_SW_Tex2D *tex = _r_sw_tex_from_handle(p->tex);
	if (tex == 0) return;

	// Intersect dst with lane clip
	Rng2F32 dst = p->dst;
	i32 x0 = (i32)(dst.min.x > clip.min.x ? dst.min.x : clip.min.x);
	i32 y0 = (i32)(dst.min.y > clip.min.y ? dst.min.y : clip.min.y);
	i32 x1 = (i32)(dst.max.x < clip.max.x ? dst.max.x : clip.max.x);
	i32 y1 = (i32)(dst.max.y < clip.max.y ? dst.max.y : clip.max.y);
	if (x0 >= x1 || y0 >= y1) return;

	// Kernel: radius = ceil(3 * sigma), capped at 8 → max 17×17 = 289 taps
	i32 kr = (i32)(3.f * p->blur_size + 0.9999f);
	if (kr > 8) kr = 8;
	i32 kd = 2 * kr + 1;

	// Compute kernel weights once into scratch (not per pixel)
	Temp_Arena scratch = get_scratch();
	f32 *kweights = push_array(scratch.arena, f32, (usize)(kd * kd));

	f32 sig2_inv = 1.f / (2.f * p->blur_size * p->blur_size);
	f32 wsum = 0.f;
	for (i32 ky = -kr; ky <= kr; ky++)
	{
		for (i32 kx = -kr; kx <= kr; kx++)
		{
			f32 w = _r_sw_expf_neg((f32)(kx*kx + ky*ky) * sig2_inv);
			kweights[(ky + kr) * kd + (kx + kr)] = w;
			wsum += w;
		}
	}
	f32 inv_wsum = 1.f / wsum;

	// UV mapping: dst screen pixel → src texture UV
	f32 dst_w  = dst.max.x - dst.min.x;
	f32 dst_h  = dst.max.y - dst.min.y;
	f32 du_dx  = (p->src.max.x - p->src.min.x) / dst_w;
	f32 dv_dy  = (p->src.max.y - p->src.min.y) / dst_h;
	f32 du_tap = 1.f / (f32)tex->size.x; // one texel step in U
	f32 dv_tap = 1.f / (f32)tex->size.y; // one texel step in V

	for (i32 y = y0; y < y1; y++)
	{
		f32 v0 = p->src.min.y + ((f32)y + 0.5f - dst.min.y) * dv_dy;
		for (i32 x = x0; x < x1; x++)
		{
			f32 u0 = p->src.min.x + ((f32)x + 0.5f - dst.min.x) * du_dx;
			f32 acc_r = 0.f, acc_g = 0.f, acc_b = 0.f, acc_a = 0.f;

			for (i32 ky = -kr; ky <= kr; ky++)
			{
				for (i32 kx = -kr; kx <= kr; kx++)
				{
					f32 w = kweights[(ky + kr) * kd + (kx + kr)] * inv_wsum;
					Vec4F32 s = _r_sw_tex_sample_rgba8(tex,
						u0 + (f32)kx * du_tap,
						v0 + (f32)ky * dv_tap,
						1); // nearest; bilinear would cost 4× per tap
					acc_r += s.x * w;
					acc_g += s.y * w;
					acc_b += s.z * w;
					acc_a += s.w * w;
				}
			}

			// Pack blurred RGB and use blurred alpha for blend_mode-aware write
			u32 src_rgb = _r_sw_pack_color(v4f(acc_r, acc_g, acc_b, 0.f));
			u32 src_a8  = (u32)(acc_a * 255.f + 0.5f);
			if (src_a8 > 255) src_a8 = 255;
			_r_sw_blend_pixel(&win->pixels[(usize)y * win->width + (usize)x],
							  src_rgb, src_a8, blend_mode, 1.f);
		}
	}

	release_scratch(scratch);
}

#ifdef VKDA_WIN
#endif
