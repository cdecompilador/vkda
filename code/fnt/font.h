#pragma once

#include "../render/render.h"

/* Font rendering and glyph caching module */

struct FNT_CachedGlyphInfo
{
	/* key */
	u32 codepoint;
	u32 size_slot;
	u32 font_id;
	/* atlas region */
	RectU16 rect;
	i16     origin_y;
	/* free list within bucket */
	struct FNT_CachedGlyphInfo *next_free;
	b32                         occupied;
};
typedef struct FNT_CachedGlyphInfo FNT_CachedGlyphInfo;

struct FNT_CachedGlyphInfo_Bucket
{
	struct FNT_CachedGlyphInfo_Bucket *next;
	FNT_CachedGlyphInfo               *entries;
	u32                                count;
	FNT_CachedGlyphInfo               *free_first;
};
typedef struct FNT_CachedGlyphInfo_Bucket FNT_CachedGlyphInfo_Bucket;

struct FNT_GlyphCache
{
	Arena                      *arena;
	R_Handle                    atlas_tex;
	u32                         atlas_w;
	u32                         atlas_h;
	u32                         shelf_x, shelf_y, shelf_h;
	u32                         atlas_alloc_lock;
	FNT_CachedGlyphInfo_Bucket *bucket_first;
};
typedef struct FNT_GlyphCache FNT_GlyphCache;

root_function void                  fnt_cache_init(Arena *arena);
root_function FNT_CachedGlyphInfo  *fnt_cache_find(u32 codepoint, u32 size_slot, u32 font_id);
root_function void                  fnt_cache_lock(void);
root_function void                  fnt_cache_unlock(void);
root_function b32                   fnt_atlas_alloc(u32 w, u32 h, u32 *out_x, u32 *out_y);
root_function void                  fnt_cache_push_bucket(FNT_CachedGlyphInfo_Bucket *bucket_first,
                                                          FNT_CachedGlyphInfo_Bucket *bucket_last);
root_function void                  fnt_draw_glyph(Arena *frame_arena, u32 codepoint, f32 font_size,
                                                   f32 x, f32 y, Vec4F32 cont_color,
                                                   Vec4F32 fill_color, f32 *advance);
