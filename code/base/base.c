#include "base.h"
#include "../os/os.h"

root_function usize
align_forward_usize(usize value, usize alignment)
{
    return (value + alignment - 1) & ~(alignment - 1);
}

root_function void *
align_forward_ptr(void *raw_ptr, usize alignment)
{
	return (void *)align_forward_usize((usize)raw_ptr, alignment);
}

root_function void
mem_clear(void *dst, usize size)
{
#ifdef DEBUG
	__builtin_memset(dst, magic_debug_byte, size);
#else
	__builtin_memset(dst, 0, size);
#endif
}

root_function void
mem_zero(void *dst, usize size)
{
	__builtin_memset(dst, 0, size);
}

root_function void
mem_copy(void *dst, void *src, usize size)
{
	__builtin_memcpy(dst, src, size);
}

root_function void
mem_move(void *dst, void *src, usize size)
{
	__builtin_memmove(dst, src, size);
}

root_function b32
mem_match(void *_a, void *_b, usize len)
{
	u8 *a = (u8 *)_a;
	u8 *b = (u8 *)_b;
	for (usize i = 0; i < len; i++)
	{
		if (a[i] != b[i])
			return 0;
	}

	return 1;
}

root_function u32
xorshift32_next(Xorshift32 *rng)
{
	u32 x = rng->state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng->state = x;
	return x;
}

root_function f32
xorshift32_f32(Xorshift32 *rng)
{
	return (f32)(xorshift32_next(rng) & 0xFFFFFF) / (f32)0x1000000;
}

root_function f32
xorshift32_range(Xorshift32 *rng, f32 lo, f32 hi)
{
	return lo + xorshift32_f32(rng) * (hi - lo);
}

/* Arenas */

#if defined(DEBUG) && !defined(ASAN_ENABLED)
/* NOTE(cdecompilador): direcciones deterministas entre ejecuciones para que los punteros del
 * debugger sean reproducibles, bajo asan se desactiva porque choca con las reservas del runtime */
global_variable u64 g_debug_arena_base_address = 0x10000000000;
#endif

root_function Arena *
_arena_alloc(ArenaParams *params)
{
	usize reserve_size = align_forward_usize(params->reserve_size, g_page_size);
	usize commit_size  = align_forward_usize(params->commit_size, g_page_size);
	if (commit_size > reserve_size) commit_size = reserve_size;
	if (commit_size < arena_header_size)
		commit_size = align_forward_usize(arena_header_size, g_page_size);

	void *base_address = params->optional_backing_buffer;
	if (base_address == 0)
	{
		void *fixed_base_address = params->fixed_base_address;
#if defined(DEBUG) && !defined(ASAN_ENABLED)
		if (fixed_base_address == 0)
		{
			usize bump = align_forward_usize(reserve_size, kb(64));
			fixed_base_address = (void *)(usize)atomic_add_i64(&g_debug_arena_base_address,
			                                                   (i64)bump);
		}
#endif
		base_address = os_mem_reserve(fixed_base_address, reserve_size);
		if (base_address == 0 && fixed_base_address != 0)
			base_address = os_mem_reserve(0, reserve_size);
		assert_always(base_address != 0);
		assert_always(os_mem_commit(base_address, commit_size));
	}

	Arena *arena = (Arena *)base_address;
	arena->prev         = 0;
	arena->tail         = arena;
	arena->flags        = params->flags;
	arena->reserve_size = reserve_size;
	arena->commit_size  = commit_size;
	arena->reserved     = reserve_size;
	arena->committed    = commit_size;
	arena->base_address = (u8 *)base_address;
	arena->used         = arena_header_size;
	arena->name         = params->name;
#ifdef DEBUG
	arena->debug_owner_lane = (u32)-1;
	mem_clear(arena->base_address + arena_header_size, commit_size - arena_header_size);
#endif
	asan_poison_memory_region(arena->base_address + arena_header_size,
	                          commit_size - arena_header_size);

	return arena;
}

root_function void *
_arena_push(Arena *arena, usize size, usize alignment, b32 clear_to_zero)
{
#ifdef DEBUG
	if (arena->debug_owner_lane != (u32)-1 && arena->debug_owner_lane != l_lane_index)
	{
		os_con_write(S("Lane affinity violation on arena "));
		os_con_write(arena->name);
		os_con_write(S("\n"));
		break_debugger();
	}
#endif

	Arena *current      = arena->tail;
	usize  aligned_used = align_forward_usize(current->used, alignment);
	usize  next_used    = aligned_used + size;

	if (next_used > current->reserved)
	{
		if (current->flags & ArenaFlag_NoChain)
		{
			os_con_write(S("Arena overflow on "));
			os_con_write(arena->name);
			os_con_write(S("\n"));
			break_debugger();
			os_exit(1);
		}

		usize reserve_size = current->reserve_size;
		usize commit_size  = current->commit_size;
		if (size + alignment + arena_header_size > reserve_size)
		{
			reserve_size = align_forward_usize(size + alignment + arena_header_size, g_page_size);
			commit_size  = reserve_size;
		}
		Arena *new_block = arena_alloc(.reserve_size = reserve_size,
		                               .commit_size  = commit_size,
		                               .flags        = current->flags,
		                               .name         = current->name);
		new_block->prev = current;
#ifdef DEBUG
		new_block->debug_owner_lane = arena->debug_owner_lane;
#endif
		arena->tail = new_block;

		current      = new_block;
		aligned_used = align_forward_usize(current->used, alignment);
		next_used    = aligned_used + size;
	}

	if (next_used > current->committed)
	{
		usize needed         = next_used - current->committed;
		usize aligned_commit = align_forward_usize(needed, current->commit_size);
		if (current->committed + aligned_commit > current->reserved)
			aligned_commit = current->reserved - current->committed;

		u8 *commit_ptr = current->base_address + current->committed;
		assert_always(os_mem_commit(commit_ptr, aligned_commit));
#ifdef DEBUG
		mem_clear(commit_ptr, aligned_commit);
#endif
		asan_poison_memory_region(commit_ptr, aligned_commit);
		current->committed += aligned_commit;
	}

	void *result = current->base_address + aligned_used;
	current->used = next_used;

	asan_unpoison_memory_region(result, size);
	if (clear_to_zero)
		mem_zero(result, size);

	return result;
}

root_function void
arena_clear(Arena *arena)
{
	for (Arena *block = arena->tail; block != arena; )
	{
		Arena *prev = block->prev;
		os_mem_release(block->base_address, block->reserved);
		block = prev;
	}
	arena->tail = arena;

	u8 *used_ptr = arena->base_address + arena_header_size;
	/* NOTE(yago.aispuro): hay que desenvenenar antes de rellenar porque el hueco de alineacion
	 * entre pushes se queda envenenado, asi que [header, used) no es todo memoria viva */
#ifdef DEBUG
	asan_unpoison_memory_region(used_ptr, arena->used - arena_header_size);
	mem_clear(used_ptr, arena->used - arena_header_size);
#endif
	asan_poison_memory_region(used_ptr, arena->committed - arena_header_size);
	arena->used = arena_header_size;
}

root_function void
arena_release(Arena *arena)
{
	for (Arena *block = arena->tail; block != 0; )
	{
		Arena *prev = block->prev;
		os_mem_release(block->base_address, block->reserved);
		block = prev;
	}
}

root_function Temp_Arena
temp_arena_get(Arena *arena)
{
	Temp_Arena ta;
	ta.arena      = arena;
	ta.saved_tail = arena->tail;
	ta.saved_used = arena->tail->used;
	return ta;
}

root_function void
temp_arena_release(Temp_Arena ta)
{
	for (Arena *block = ta.arena->tail; block != ta.saved_tail; )
	{
		Arena *prev = block->prev;
		os_mem_release(block->base_address, block->reserved);
		block = prev;
	}
	ta.arena->tail = ta.saved_tail;

	Arena *tail = ta.saved_tail;
	if (tail->used > ta.saved_used)
	{
		usize size = tail->used - ta.saved_used;
		u8   *ptr  = tail->base_address + ta.saved_used;
#ifdef DEBUG
		asan_unpoison_memory_region(ptr, size);
		mem_clear(ptr, size);
#endif
		asan_poison_memory_region(ptr, size);
	}
	tail->used = ta.saved_used;
}

/* Ring buffers */

root_function usize
wrapped_write(u8 *ring_base_address, usize ring_size, usize ring_pos,
              void *src_data, usize src_data_size)
{
	usize ring_offset        = ring_pos % ring_size;
	usize bytes_before_split = ring_size - ring_offset;
	usize pre_split_bytes    = min(bytes_before_split, src_data_size);
	usize post_split_bytes   = src_data_size - pre_split_bytes;

	mem_copy(ring_base_address + ring_offset, src_data, pre_split_bytes);
	mem_copy(ring_base_address, (u8 *)src_data + pre_split_bytes, post_split_bytes);

	return src_data_size;
}

root_function usize
wrapped_read(u8 *ring_base_address, usize ring_size, usize ring_pos,
             void *dst_data, usize read_size)
{
	usize ring_offset        = ring_pos % ring_size;
	usize bytes_before_split = ring_size - ring_offset;
	usize pre_split_bytes    = min(bytes_before_split, read_size);
	usize post_split_bytes   = read_size - pre_split_bytes;

	mem_copy(dst_data, ring_base_address + ring_offset, pre_split_bytes);
	mem_copy((u8 *)dst_data + pre_split_bytes, ring_base_address, post_split_bytes);

	return read_size;
}

root_function GuardedRing
guarded_ring_make(u8 *base_address, usize size)
{
	GuardedRing result = {0};
	result.ring.base_address = base_address;
	result.ring.size         = size;
	result.mutex             = os_mutex_alloc();
	result.cond_var          = os_cond_var_alloc();
	return result;
}

/* NOTE(yago.aispuro): timeout_ms == 0 es el camino no bloqueante, no toca la condition variable */
root_function b32
guarded_ring_push_or_wait(GuardedRing *guarded_ring, void *message, usize message_size,
                          u32 timeout_ms)
{
	b32 pushed = 0;
	Ring *ring = &guarded_ring->ring;

	os_mutex_take(guarded_ring->mutex);
	for (;;)
	{
		usize bytes_unconsumed = ring->write_pos - ring->read_pos;
		usize bytes_available  = ring->size - bytes_unconsumed;
		if (bytes_available >= sizeof(message_size) + message_size)
		{
			ring->write_pos += wrapped_write(ring->base_address, ring->size, ring->write_pos,
			                                 &message_size, sizeof(message_size));
			ring->write_pos += wrapped_write(ring->base_address, ring->size, ring->write_pos,
			                                 message, message_size);
			pushed = 1;
			break;
		}

		if (timeout_ms == 0)
			break;
		if (!os_cond_var_wait(guarded_ring->cond_var, guarded_ring->mutex, timeout_ms))
			break;
	}
	os_mutex_drop(guarded_ring->mutex);

	if (pushed)
		os_cond_var_broadcast(guarded_ring->cond_var);

	return pushed;
}

root_function b32
guarded_ring_pop_or_wait(GuardedRing *guarded_ring, void *message_out, usize message_out_size,
                         u32 timeout_ms)
{
	b32 popped = 0;
	Ring *ring = &guarded_ring->ring;

	os_mutex_take(guarded_ring->mutex);
	for (;;)
	{
		usize bytes_unconsumed = ring->write_pos - ring->read_pos;
		if (bytes_unconsumed >= sizeof(usize))
		{
			usize message_size = 0;
			ring->read_pos += wrapped_read(ring->base_address, ring->size, ring->read_pos,
			                               &message_size, sizeof(message_size));

			usize copy_size = min(message_size, message_out_size);
			ring->read_pos += wrapped_read(ring->base_address, ring->size, ring->read_pos,
			                               message_out, copy_size);
			ring->read_pos += message_size - copy_size;
			popped = 1;
			break;
		}

		if (timeout_ms == 0)
			break;
		if (!os_cond_var_wait(guarded_ring->cond_var, guarded_ring->mutex, timeout_ms))
			break;
	}
	os_mutex_drop(guarded_ring->mutex);

	if (popped)
		os_cond_var_broadcast(guarded_ring->cond_var);

	return popped;
}

/* Thread-local scratch arena */

local_variable Arena *_l_scratch_arenas[scratch_arena_count];
local_variable b32 _l_in_use_arenas[scratch_arena_count];
/* NOTE(cdecompilador): l_lane_index declarado en base.h por su uso en _arena_push */
global_variable void *g_broadcast_memory;
global_variable OS_Barrier g_barrier;
global_variable u32 g_lane_count;

root_function void
lane_range(usize work_values_count, usize *range_start, usize *range_end)
{
	usize values_per_lane = work_values_count / lane_count();
	usize leftover_values_count = work_values_count % lane_count();
	b32 lane_has_leftover = lane_index() < leftover_values_count;
	usize leftovers_before_this_lane_index = (lane_has_leftover ? lane_index() : leftover_values_count);
	usize lane_first_value_index = (values_per_lane * lane_index() + leftovers_before_this_lane_index);
	usize lane_last_value_index = lane_first_value_index + values_per_lane + !!lane_has_leftover;

	*range_start = lane_first_value_index;
	*range_end = lane_last_value_index;
}

root_function void
tc_initialize(u32 lane_index)
{
    /* NOTE(cdecompilador): Allocate first arena and broadcast memory on it, the rest
	 * will be lazy initialized */
	l_lane_index = lane_index;

	/* NOTE(yago.aispuro): las scratch son NoChain porque vpush_stringf y sb_build hacen
	 * aritmetica sobre un unico bloque, si encadenasen los punteros de salida serian basura */
	_l_scratch_arenas[0] = arena_alloc(.reserve_size = scratch_arena_size,
	                                   .commit_size  = scratch_arena_size,
	                                   .flags        = ArenaFlag_NoChain,
	                                   .name         = S("scratch"));
}

root_function Arena *
tc_get_scratch_arena(void)
{
	for (i32 arena_index = 0; arena_index < scratch_arena_count; arena_index++)
	{
		if (!_l_in_use_arenas[arena_index]) {
			if (_l_scratch_arenas[arena_index] == 0)
			{
				_l_scratch_arenas[arena_index] = arena_alloc(.reserve_size = scratch_arena_size,
				                                             .commit_size  = scratch_arena_size,
				                                             .flags        = ArenaFlag_NoChain,
				                                             .name         = S("scratch"));
			}

			_l_in_use_arenas[arena_index] = 1;
#ifdef DEBUG
			_l_scratch_arenas[arena_index]->debug_owner_lane = l_lane_index;
#endif
			return _l_scratch_arenas[arena_index];
		}
	}

#ifdef DEBUG
	/* TODO(cdecompilador): Include the thread name and more information */
	os_con_write(S("Limit of scratch arenas reached\n"));
	break_debugger();
#endif

	return _l_scratch_arenas[0];
}

root_function void
tc_release_scratch_arena(Arena *scratch)
{
	b32 found = 0;
	for (i32 arena_index = 0; arena_index < scratch_arena_count; arena_index++)
	{
		if (_l_scratch_arenas[arena_index] == scratch) {
			_l_in_use_arenas[arena_index] = 0;
			found = 1;
			break;
		}
	}

#ifdef DEBUG
	if (!found) {
		/* TODO(cdecompilador): Include the thread name and more information */
		os_con_write(S("Tried to release an already released scratch\n"));
		break_debugger();
	}
#else
	(void)found;
#endif
}

root_function void
tc_lane_barrier_wait(void *broadcast_ptr, u64 broadcast_size, u64 broadcast_src_lane_index)
{
	assert_always(broadcast_size <= max_broadcast_size);

	/* NOTE(cdecompilador): If THIS THREAD is doing the broadcast we copy -> g_broadcast */
	if (broadcast_ptr != 0 && l_lane_index == broadcast_src_lane_index)
	{
		mem_copy(g_broadcast_memory, broadcast_ptr, broadcast_size);
	}

	os_barrier_wait(g_barrier);

	/* NOTE(cdecompilador): If other thread is doing the broadcast we cpy -> broadcast_ptr */
	if (broadcast_ptr != 0 && l_lane_index != broadcast_src_lane_index)
	{
		mem_copy(broadcast_ptr, g_broadcast_memory, broadcast_size);
	}

	os_barrier_wait(g_barrier);
}

root_function String8
S(char *c_str)
{
	String8 result;
	result.str = (u8 *)c_str;
	result.size = 0;
	u8 *ptr = (u8 *)c_str;
	while (*ptr != '\0')
	{
		result.size++;
		ptr++;
	}

	return result;
}

root_function void
string8_codepoint(u8 *chr, u32 *codepoint_out, u32 *byte_count_out)
{
	u8 b = *chr;
	if (b < 0x80)             { *codepoint_out = b;         *byte_count_out = 1; }
	else if ((b & 0xE0) == 0xC0) { *codepoint_out = b & 0x1F; *byte_count_out = 2; }
	else if ((b & 0xF0) == 0xE0) { *codepoint_out = b & 0x0F; *byte_count_out = 3; }
	else if ((b & 0xF8) == 0xF0) { *codepoint_out = b & 0x07; *byte_count_out = 4; }
	else { *codepoint_out = 0xFFFD; *byte_count_out = 1; return; }

	for (u32 i = 1; i < *byte_count_out; i++)
		*codepoint_out = (*codepoint_out << 6) | (chr[i] & 0x3F);
}

root_function String16
string8_to_string16(Arena *arena, String8 src)
{
	usize u16_count = 0;
	usize i = 0;
	while (i < src.size)
	{
		u32 cp, bytes;
		string8_codepoint(src.str + i, &cp, &bytes);
		i += bytes;
		u16_count += (cp >= 0x10000) ? 2 : 1;
	}

	u16 *buf = push_array(arena, u16, u16_count + 1);
	usize out = 0;
	i = 0;
	while (i < src.size)
	{
		u32 cp, bytes;
		string8_codepoint(src.str + i, &cp, &bytes);
		i += bytes;

		if (cp >= 0x10000)
		{
			u32 u = cp - 0x10000;
			buf[out++] = (u16)(0xD800 + (u >> 10));
			buf[out++] = (u16)(0xDC00 + (u & 0x3FF));
		}
		else
		{
			buf[out++] = (u16)cp;
		}
	}
	buf[out] = 0;

	String16 result;
	result.str = buf;
	result.size = u16_count;
	return result;
}

root_function char *
string8_to_cstring(Arena *arena, String8 src)
{
	u8 *dst = push_array(arena, u8, src.size + 1);
	mem_copy(dst, src.str, src.size);

	return (char *)dst;
}

internal_function b32
_fmt_match(char **p, char *kw)
{
	char *a = *p, *b = kw;
	while (*b && *a == *b) { a++; b++; }
	if (!*b) { *p = a; return 1; }
	return 0;
}

internal_function u32
_fmt_parse_precision(char **p, u32 def)
{
	char *q = *p;
	u32 n = def;
	if (q[0] == '.' && q[1] >= '0' && q[1] <= '9')
	{
		q++;
		n = 0;
		while (*q >= '0' && *q <= '9') { n = n * 10 + (u32)(*q - '0'); q++; }
		if (n > 17) n = 17;
		*p = q;
	}

	return n;
}

internal_function void
_push_str_u64(Arena *arena, u64 val)
{
	if (val == 0) { push_array(arena, u8, 1)[0] = '0'; return; }
	u8 tmp[20]; u32 n = 0;
	for (; val > 0; val /= 10) tmp[n++] = (u8)('0' + val % 10);
	u8 *out = push_array(arena, u8, n);
	for (u32 i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
}

internal_function void
_push_str_i64(Arena *arena, i64 val)
{
	if (val < 0) { push_array(arena, u8, 1)[0] = '-'; _push_str_u64(arena, (u64)-val); }
	else _push_str_u64(arena, (u64)val);
}

internal_function void
_push_str_codepoint(Arena *arena, u32 cp)
{
	if      (cp < 0x80)    { push_array(arena, u8, 1)[0] = (u8)cp; }
	else if (cp < 0x800)   { u8 *b = push_array(arena, u8, 2); b[0]=(u8)(0xC0|(cp>>6));  b[1]=(u8)(0x80|(cp&0x3F)); }
	else if (cp < 0x10000) { u8 *b = push_array(arena, u8, 3); b[0]=(u8)(0xE0|(cp>>12)); b[1]=(u8)(0x80|((cp>>6)&0x3F));  b[2]=(u8)(0x80|(cp&0x3F)); }
	else                   { u8 *b = push_array(arena, u8, 4); b[0]=(u8)(0xF0|(cp>>18)); b[1]=(u8)(0x80|((cp>>12)&0x3F)); b[2]=(u8)(0x80|((cp>>6)&0x3F)); b[3]=(u8)(0x80|(cp&0x3F)); }
}

internal_function String8
_push_string(Arena *arena, char *str)
{
	usize len = 0;
	for (char *p = str; *p; p++) len++;
	u8 *out = push_array(arena, u8, len);
	for (usize i = 0; i < len; i++) out[i] = (u8)str[i];
	return (String8){out, len};
}

internal_function void
_push_str_f64(Arena *arena, f64 value, u32 precision)
{
	if (value != value)
	{
		_push_string(arena, "nan");
		return;
	}
	if (value < 0)
	{
		push_array(arena, u8, 1)[0] = '-';
		value = -value;
	}
	if (value * 0.0 != 0.0 || value >= 18446744073709551616.0)
	{
		_push_string(arena, "inf");
		return;
	}

	u64 natural_part = (u64)value;
	f64 frac         = value - (f64)natural_part;

	/* NOTE(yago.aispuro): se redondea sobre la fraccion escalada en vez de sumar 0.5*10^-p al
	 * valor entero, que pierde un ulp en los empates (2.75 con precision 1 daba 2.7) */
	f64 scale = 1.0;
	for (u32 i = 0; i < precision; i++) scale *= 10.0;

	u64 frac_digits = (u64)(frac * scale + 0.5);
	if (frac_digits >= (u64)scale)
	{
		natural_part += 1;
		frac_digits   = 0;
	}

	_push_str_u64(arena, natural_part);

	if (precision > 0)
	{
		u8 *out = push_array(arena, u8, precision + 1);
		out[0] = '.';
		for (u32 i = precision; i > 0; i--)
		{
			out[i]       = (u8)('0' + (u32)(frac_digits % 10));
			frac_digits /= 10;
		}
	}
}

root_function String8
vpush_stringf(Arena *arena, char *fmt, _va_list ap)
{
	Temp_Arena scratch = get_scratch();
	Arena *t      = scratch.arena;
	Arena *t_tail = t->tail;
	usize  base   = t_tail->used;

	for (char *p = fmt; *p; )
	{
		if (*p == '#' && p[1] == '%')
		{
			p += 2;
			if (_fmt_match(&p, "c"))
			{
				u8 *ptr = _va_arg(ap, u8 *);
				usize len = _va_arg(ap, usize);
				u8 *out = push_array(t, u8, len);
				mem_copy(out, ptr, len);
			}
			else
			{
				u32 bits = 0; b32 sig = 0; b32 is_sz = 0;
				if      (_fmt_match(&p, "u64"))   bits = 64;
				else if (_fmt_match(&p, "u32"))   bits = 32;
				else if (_fmt_match(&p, "u16"))   bits = 16;
				else if (_fmt_match(&p, "usize")) is_sz = 1;
				else if (_fmt_match(&p, "u8"))    bits = 8;
				else if (_fmt_match(&p, "i64"))   { bits = 64; sig = 1; }
				else if (_fmt_match(&p, "i32"))   { bits = 32; sig = 1; }
				else if (_fmt_match(&p, "i16"))   { bits = 16; sig = 1; }
				else if (_fmt_match(&p, "i8"))    { bits =  8; sig = 1; }

				if (bits || is_sz)
				{
					void  *ptr = _va_arg(ap, void *);
					usize  len = _va_arg(ap, usize);
					for (usize i = 0; i < len; i++)
					{
						if (i > 0) { u8 *sep = push_array(t, u8, 2); sep[0]=','; sep[1]=' '; }
						if (is_sz) _push_str_u64(t, ((usize *)ptr)[i]);
						else if (!sig)
						{
							u64 v = bits==8  ? ((u8  *)ptr)[i] :
							        bits==16 ? ((u16 *)ptr)[i] :
							        bits==32 ? ((u32 *)ptr)[i] : ((u64 *)ptr)[i];
							_push_str_u64(t, v);
						}
						else
						{
							i64 v = bits==8  ? ((i8  *)ptr)[i] :
							        bits==16 ? ((i16 *)ptr)[i] :
							        bits==32 ? ((i32 *)ptr)[i] : ((i64 *)ptr)[i];
							_push_str_i64(t, v);
						}
					}
				}
				else { u8 *e = push_array(t, u8, 2); e[0]='#'; e[1]='%'; }
			}
		}
		else if (*p == '%')
		{
			p++;
			if      (_fmt_match(&p, "u64"))   _push_str_u64(t, _va_arg(ap, u64));
			else if (_fmt_match(&p, "u32"))   _push_str_u64(t, (u64)_va_arg(ap, u32));
			else if (_fmt_match(&p, "u16"))   _push_str_u64(t, (u64)_va_arg(ap, u32));
			else if (_fmt_match(&p, "usize")) _push_str_u64(t, (u64)_va_arg(ap, usize));
			else if (_fmt_match(&p, "u8"))    _push_str_u64(t, (u64)_va_arg(ap, u32));
			else if (_fmt_match(&p, "i64"))   _push_str_i64(t, _va_arg(ap, i64));
			else if (_fmt_match(&p, "i32"))   _push_str_i64(t, (i64)_va_arg(ap, i32));
			else if (_fmt_match(&p, "i16"))   _push_str_i64(t, (i64)_va_arg(ap, i32));
			else if (_fmt_match(&p, "i8"))    _push_str_i64(t, (i64)_va_arg(ap, i32));
			else if (_fmt_match(&p, "f32")) { u32 prec = _fmt_parse_precision(&p, 6); _push_str_f64(t, _va_arg(ap, f64), prec); }
			else if (_fmt_match(&p, "f64")) { u32 prec = _fmt_parse_precision(&p, 6); _push_str_f64(t, _va_arg(ap, f64), prec); }
			else if (_fmt_match(&p, "b32"))
			{
				b32 v = _va_arg(ap, b32);
				_push_string(t, v ? "true" : "false");
			}
			else if (_fmt_match(&p, "cstr")) _push_string(t, _va_arg(ap, char *));
			else if (_fmt_match(&p, "c"))    _push_str_codepoint(t, _va_arg(ap, u32));
			else if (_fmt_match(&p, "str"))
			{
				String8 s = _va_arg(ap, String8);
				u8 *dst = push_array(t, u8, s.size);
				mem_copy(dst, s.str, s.size);
			}
			else push_array(t, u8, 1)[0] = '%';
		}
		else
		{
			char *run_start = p;
			while (*p && *p != '%' && !(*p == '#' && p[1] == '%')) p++;
			usize run_size = (usize)(p - run_start);
			u8 *out = push_array(t, u8, run_size);
			mem_copy(out, run_start, run_size);
		}
	}

	assert_always(t->tail == t_tail);
	usize len = t_tail->used - base;
	u8 *buf   = t_tail->base_address + base;
	u8 *out   = push_array(arena, u8, len);
	mem_copy(out, buf, len);

	release_scratch(scratch);

	return (String8){out, len};
}

root_function String8
push_stringf(Arena *arena, char *fmt, ...)
{
	_va_list ap;
	_va_start(ap, fmt);
	String8 result = vpush_stringf(arena, fmt, ap);
	_va_end(ap);

	return result;
}

root_function StringBuilder8
sb_init(Arena *arena)
{
	StringBuilder8 result;
	result.saved_arena = temp_arena_get(arena);
	return result;
}

root_function void
sb_pushf(StringBuilder8 *sb, char *fmt, ...)
{
	_va_list ap;
	_va_start(ap, fmt);
	vpush_stringf(sb->saved_arena.arena, fmt, ap);
	_va_end(ap);
}

root_function String8
sb_build(StringBuilder8 *sb)
{
	Arena *tail = sb->saved_arena.arena->tail;
	assert_always(tail == sb->saved_arena.saved_tail);

	String8 result;
	result.str  = tail->base_address + sb->saved_arena.saved_used;
	result.size = tail->used - sb->saved_arena.saved_used;
	return result;
}

root_function Vec2F32
v2f(float x, float y)
{
	Vec2F32 r;
	r.x = x;
	r.y = y;
	return r;
}

root_function Vec4F32
v4f(float x, float y, float z, float w)
{
	Vec4F32 r;
	r.x = x;
	r.y = y;
	r.z = z;
	r.w = w;
	return r;
}

root_function Vec4F32
v4f_0(void)
{
	return v4f(0.f, 0.f, 0.f, 0.f);
}

root_function Rng2F32
rng2f(Vec2F32 mn, Vec2F32 mx)
{
	Rng2F32 r;
	r.min = mn;
	r.max = mx;
	return r;
}

root_function Vec2S32
v2s32(i32 x, i32 y)
{
	Vec2S32 v;
	v.x = x;
	v.y = y;
	return v;
}

root_function Rng2S32
rng2s32(Vec2S32 mn, Vec2S32 mx)
{
	Rng2S32 r;
	r.min = mn;
	r.max = mx;
	return r;
}

root_function Mat3x3F32
mat3x3f_identity(void)
{
	Mat3x3F32 r = {0};
	r.v[0][0] = 1.f;
	r.v[1][1] = 1.f;
	r.v[2][2] = 1.f;
	return r;
}

root_function Mat3x3F32
mat3x3f_translate(Vec2F32 offset)
{
	Mat3x3F32 r = mat3x3f_identity();
	r.v[0][2] = offset.x;
	r.v[1][2] = offset.y;
	return r;
}

root_function Mat3x3F32
mat3x3f_scale(Vec2F32 scale)
{
	Mat3x3F32 r = mat3x3f_identity();
	r.v[0][0] = scale.x;
	r.v[1][1] = scale.y;
	return r;
}

root_function Mat3x3F32
mat3x3f_mul(Mat3x3F32 a, Mat3x3F32 b)
{
	Mat3x3F32 r = {0};
	for (u32 row = 0; row < 3; row++)
		for (u32 col = 0; col < 3; col++)
			for (u32 k = 0; k < 3; k++)
				r.v[row][col] += a.v[row][k] * b.v[k][col];
	return r;
}

root_function Mat4x4F32
mat4x4f_identity(void)
{
	Mat4x4F32 r = {0};
	r.v[0][0] = 1.f;
	r.v[1][1] = 1.f;
	r.v[2][2] = 1.f;
	r.v[3][3] = 1.f;
	return r;
}

root_function Mat4x4F32
mat4x4f_mul(Mat4x4F32 a, Mat4x4F32 b)
{
	Mat4x4F32 r = {0};
	for (u32 row = 0; row < 4; row++)
		for (u32 col = 0; col < 4; col++)
			for (u32 k = 0; k < 4; k++)
				r.v[row][col] += a.v[row][k] * b.v[k][col];
	return r;
}

root_function Vec4F32
mat4x4f_mul_v4f(Mat4x4F32 m, Vec4F32 v)
{
	Vec4F32 r;
	r.x = m.v[0][0]*v.x + m.v[0][1]*v.y + m.v[0][2]*v.z + m.v[0][3]*v.w;
	r.y = m.v[1][0]*v.x + m.v[1][1]*v.y + m.v[1][2]*v.z + m.v[1][3]*v.w;
	r.z = m.v[2][0]*v.x + m.v[2][1]*v.y + m.v[2][2]*v.z + m.v[2][3]*v.w;
	r.w = m.v[3][0]*v.x + m.v[3][1]*v.y + m.v[3][2]*v.z + m.v[3][3]*v.w;
	return r;
}

root_function u32
cubic_roots_01(float a, float b, float c, float d, float roots[3])
{
	u32 count = 0;
	float eps = 1e-6f;

	if (a < 0.f) { a = -a; b = -b; c = -c; d = -d; }

	if (a < eps)
	{
		if (b < 0.f) { b = -b; c = -c; d = -d; }
		if (b < eps)
		{
			if (c < 0.f) { c = -c; d = -d; }
			if (c > eps)
			{
				float t = -d / c;
				if (t >= 0.f && t <= 1.f) roots[count++] = t;
			}
			return count;
		}
		float disc = c * c - 4.f * b * d;
		if (disc < 0.f) return 0;
		float sq = disc;
		{
			if (sq > 0.f)
			{
				union { float f; u32 i; } u;
				u.f = sq;
				u.i = (1 << 29) + (u.i >> 1) - (1 << 22);
				u.f = 0.5f * (u.f + sq / u.f);
				u.f = 0.5f * (u.f + sq / u.f);
				sq = u.f;
			}
		}
		float inv2b = 0.5f / b;
		float t0 = (-c + sq) * inv2b;
		float t1 = (-c - sq) * inv2b;
		if (t0 >= 0.f && t0 <= 1.f) roots[count++] = t0;
		if (t1 >= 0.f && t1 <= 1.f && (t0 < 0.f || t0 > 1.f || (t1 - t0 > eps || t0 - t1 > eps)))
			roots[count++] = t1;
		return count;
	}

	#define _CUBIC_EVAL(t) (((a*(t) + b)*(t) + c)*(t) + d)
	#define _CUBIC_DERIV(t) ((3.f*a*(t) + 2.f*b)*(t) + c)

	i32 subdivisions = 512;
	float inv_sub = 1.f / (float)subdivisions;
	float prev_val = d;

	for (i32 i = 1; i <= subdivisions && count < 3; i++)
	{
		float t = (float)i * inv_sub;
		float val = _CUBIC_EVAL(t);

		if ((prev_val <= 0.f && val >= 0.f) || (prev_val >= 0.f && val <= 0.f))
		{
			float lo = (float)(i - 1) * inv_sub;
			float hi = t;
			float mid = 0.5f * (lo + hi);
			for (i32 iter = 0; iter < 6; iter++)
			{
				float fmid = _CUBIC_EVAL(mid);
				float flo  = _CUBIC_EVAL(lo);
				if ((flo <= 0.f && fmid >= 0.f) || (flo >= 0.f && fmid <= 0.f))
					hi = mid;
				else
					lo = mid;
				mid = 0.5f * (lo + hi);
			}
			for (i32 iter = 0; iter < 4; iter++)
			{
				float fmid = _CUBIC_EVAL(mid);
				float dfmid = _CUBIC_DERIV(mid);
				if (dfmid > eps || dfmid < -eps)
					mid = mid - fmid / dfmid;
			}
			if (mid < 0.f) mid = 0.f;
			if (mid > 1.f) mid = 1.f;

			b32 dup = 0;
			for (u32 j = 0; j < count; j++)
				if ((roots[j] - mid < eps) && (mid - roots[j] < eps)) { dup = 1; break; }
			if (!dup) roots[count++] = mid;
		}
		else
		{
			/* Near-tangent detection: same sign on both endpoints but the cubic may
			   dip to the other side inside the interval. Find the extremum of f(t)
			   via the derivative roots and check if it crosses zero. */
			float t_lo = (float)(i - 1) * inv_sub;
			float t_hi = t;
			/* f'(t) = 3at^2 + 2bt + c = 0  =>  disc = b^2 - 3ac */
			float e_disc = b*b - 3.f*a*c;
			if (e_disc >= 0.f)
			{
				float e_sq = e_disc;
				if (e_sq > 0.f)
				{
					union { float f; u32 u; } eu;
					eu.f = e_sq;
					eu.u = (1 << 29) + (eu.u >> 1) - (1 << 22);
					eu.f = 0.5f * (eu.f + e_sq / eu.f);
					eu.f = 0.5f * (eu.f + e_sq / eu.f);
					e_sq = eu.f;
				}
				float inv3a = 1.f / (3.f * a);
				float te[2];
				te[0] = (-b + e_sq) * inv3a;
				te[1] = (-b - e_sq) * inv3a;
				for (u32 ei = 0; ei < 2 && count < 3; ei++)
				{
					float te_val = te[ei];
					if (te_val <= t_lo || te_val >= t_hi) continue;
					float fe = _CUBIC_EVAL(te_val);
					/* Opposite sign: two roots bracketed in [t_lo,te_val] and [te_val,t_hi] */
					if ((prev_val > 0.f && fe < 0.f) || (prev_val < 0.f && fe > 0.f))
					{
						float segs[2][2] = {{t_lo, te_val}, {te_val, t_hi}};
						for (u32 si = 0; si < 2 && count < 3; si++)
						{
							float lo = segs[si][0], hi = segs[si][1];
							float mid = 0.5f * (lo + hi);
							for (i32 iter = 0; iter < 6; iter++)
							{
								float fmid = _CUBIC_EVAL(mid);
								float flo2 = _CUBIC_EVAL(lo);
								if ((flo2 <= 0.f && fmid >= 0.f) || (flo2 >= 0.f && fmid <= 0.f))
									hi = mid;
								else
									lo = mid;
								mid = 0.5f * (lo + hi);
							}
							for (i32 iter = 0; iter < 4; iter++)
							{
								float fmid = _CUBIC_EVAL(mid);
								float dfmid = _CUBIC_DERIV(mid);
								if (dfmid > eps || dfmid < -eps)
									mid = mid - fmid / dfmid;
							}
							if (mid < 0.f) mid = 0.f;
							if (mid > 1.f) mid = 1.f;
							b32 dup = 0;
							for (u32 j = 0; j < count; j++)
								if ((roots[j] - mid < eps) && (mid - roots[j] < eps)) { dup = 1; break; }
							if (!dup) roots[count++] = mid;
						}
					}
				}
			}
		}
		prev_val = val;
	}

	#undef _CUBIC_EVAL
	#undef _CUBIC_DERIV
	return count;
}

root_function Rng2F32
bezier3_bounds(Vec2F32 p0, Vec2F32 p1, Vec2F32 p2, Vec2F32 p3)
{
	Mat4x4F32 bernstein = {{{1.f, 0.f, 0.f, 0.f},
	                         {-3.f, 3.f, 0.f, 0.f},
	                         {3.f, -6.f, 3.f, 0.f},
	                         {-1.f, 3.f, -3.f, 1.f}}};

	Vec4F32 px = v4f(p0.x, p1.x, p2.x, p3.x);
	Vec4F32 py = v4f(p0.y, p1.y, p2.y, p3.y);
	Vec4F32 bx = mat4x4f_mul_v4f(bernstein, px);
	Vec4F32 by = mat4x4f_mul_v4f(bernstein, py);

	float min_x = p0.x, max_x = p0.x;
	float min_y = p0.y, max_y = p0.y;
	if (p3.x < min_x) min_x = p3.x;
	if (p3.x > max_x) max_x = p3.x;
	if (p3.y < min_y) min_y = p3.y;
	if (p3.y > max_y) max_y = p3.y;

	float axes_b[2] = {bx.y, by.y};
	float axes_z[2] = {bx.z, by.z};
	float axes_w[2] = {bx.w, by.w};
	float *lo[2]    = {&min_x, &min_y};
	float *hi[2]    = {&max_x, &max_y};
	float axes_x[2] = {bx.x, by.x};

	for (u32 axis = 0; axis < 2; axis++)
	{
		float qa = 3.f * axes_w[axis];
		float qb = 2.f * axes_z[axis];
		float qc = axes_b[axis];

		if (qa < 0.f) { qa = -qa; qb = -qb; qc = -qc; }

		float disc, t_roots[2];
		u32 root_count = 0;

		if (qa < 1e-6f)
		{
			if (qb < 0.f) { qb = -qb; qc = -qc; }
			if (qb > 1e-6f)
			{
				float t = -qc / qb;
				if (t > 0.f && t < 1.f) t_roots[root_count++] = t;
			}
		}
		else
		{
			disc = qb * qb - 4.f * qa * qc;
			if (disc >= 0.f)
			{
				float sq = disc;
				if (sq > 0.f)
				{
					union { float f; u32 i; } u;
					u.f = sq;
					u.i = (1 << 29) + (u.i >> 1) - (1 << 22);
					u.f = 0.5f * (u.f + sq / u.f);
					u.f = 0.5f * (u.f + sq / u.f);
					sq = u.f;
				}
				float inv2a = 0.5f / qa;
				float t0 = (-qb + sq) * inv2a;
				float t1 = (-qb - sq) * inv2a;
				if (t0 > 0.f && t0 < 1.f) t_roots[root_count++] = t0;
				if (t1 > 0.f && t1 < 1.f) t_roots[root_count++] = t1;
			}
		}

		for (u32 ri = 0; ri < root_count; ri++)
		{
			float t = t_roots[ri];
			float t2 = t * t;
			float t3 = t2 * t;
			float val = axes_x[axis] + axes_b[axis]*t + axes_z[axis]*t2 + axes_w[axis]*t3;
			if (val < *lo[axis]) *lo[axis] = val;
			if (val > *hi[axis]) *hi[axis] = val;
		}
	}

	return rng2f(v2f(min_x, min_y), v2f(max_x, max_y));
}

/* Hash set */

root_function Set
set_make(Arena *arena, u32 cap)
{
	Set s;
	s.slots = push_array(arena, u64, cap);
	s.cap   = cap;
	s.count = 0;
	return s;
}

root_function b32
set_insert(Set *s, u64 key)
{
	u32 slot = (u32)(XXH3_64bits(&key, sizeof(u64)) & (u64)(s->cap - 1));
	for (u32 i = 0; i < s->cap; i++)
	{
		u32 idx = (slot + i) & (s->cap - 1);
		if (s->slots[idx] == 0) { s->slots[idx] = key; s->count++; return 1; }
		if (s->slots[idx] == key) return 0;
	}
	return 0;
}

root_function b32
set_contains(Set *s, u64 key)
{
	u32 slot = (u32)(XXH3_64bits(&key, sizeof(u64)) & (u64)(s->cap - 1));
	for (u32 i = 0; i < s->cap; i++)
	{
		u32 idx = (slot + i) & (s->cap - 1);
		if (s->slots[idx] == 0) return 0;
		if (s->slots[idx] == key) return 1;
	}
	return 0;
}
