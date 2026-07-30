#include "font.h"

global_variable FNT_GlyphCache g_fnt_cache;

root_function void
fnt_cache_init(Arena *arena)
{
	g_fnt_cache.arena            = arena;
	g_fnt_cache.atlas_w          = 1024;
	g_fnt_cache.atlas_h          = 16384;
	g_fnt_cache.atlas_tex        = r_tex2d_alloc(R_ResourceKind_Dynamic,
	                                              v2s32(1024, 16384),
	                                              R_Tex2DFormat_RG8, 0);
	g_fnt_cache.shelf_x          = 0;
	g_fnt_cache.shelf_y          = 0;
	g_fnt_cache.shelf_h          = 0;
	g_fnt_cache.atlas_alloc_lock = 0;
	g_fnt_cache.bucket_first     = 0;
}

root_function FNT_CachedGlyphInfo *
fnt_cache_find(u32 codepoint, u32 size_slot, u32 font_id)
{
	for (FNT_CachedGlyphInfo_Bucket *b = g_fnt_cache.bucket_first; b != 0; b = b->next)
	{
		for (u32 i = 0; i < b->count; i++)
		{
			FNT_CachedGlyphInfo *e = &b->entries[i];
			if (e->occupied && e->codepoint == codepoint
				&& e->size_slot == size_slot && e->font_id == font_id)
				return e;
		}
	}
	return 0;
}

root_function void
fnt_cache_lock(void)
{
	while (atomic_add_u32(&g_fnt_cache.atlas_alloc_lock, 1) != 0)
		_mm_pause();
}

root_function void
fnt_cache_unlock(void)
{
	_InterlockedExchange((volatile long*)&g_fnt_cache.atlas_alloc_lock, 0);
}

internal_function b32
_fnt_atlas_alloc_unlocked(u32 w, u32 h, u32 *out_x, u32 *out_y)
{
	FNT_GlyphCache *c = &g_fnt_cache;
	if (c->shelf_x + w > c->atlas_w)
	{
		c->shelf_y += c->shelf_h;
		c->shelf_x  = 0;
		c->shelf_h  = 0;
	}
	if (c->shelf_y + h > c->atlas_h) return 0;
	*out_x      = c->shelf_x;
	*out_y      = c->shelf_y;
	c->shelf_x += w;
	if (h > c->shelf_h) c->shelf_h = h;
	return 1;
}

root_function b32
fnt_atlas_alloc(u32 w, u32 h, u32 *out_x, u32 *out_y)
{
	fnt_cache_lock();
	b32 result = _fnt_atlas_alloc_unlocked(w, h, out_x, out_y);
	fnt_cache_unlock();
	return result;
}

root_function void
fnt_cache_push_bucket(FNT_CachedGlyphInfo_Bucket *bucket_first,
                      FNT_CachedGlyphInfo_Bucket *bucket_last)
{
	FNT_CachedGlyphInfo_Bucket *old_head;
	do {
		old_head          = g_fnt_cache.bucket_first;
		bucket_last->next = old_head;
	} while (atomic_cas_ptr(&g_fnt_cache.bucket_first, old_head, bucket_first) != old_head);
}

