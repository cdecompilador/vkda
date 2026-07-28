#include <stdint.h>
#ifndef UNIT_TEST
#include <intrin.h>
#endif

/* Base types needed by xxHash and rest of codebase */
typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int8_t   i8;
typedef int16_t  i16;
typedef int32_t  i32;
typedef int64_t  i64;
typedef size_t   usize;
typedef float    f32;
typedef double   f64;
typedef u32      b32;

#define XXH_INLINE_ALL
#include "../../third_party/xxHash/xxhash.h"

#define func static
#define internal static
#define global_variable static
#ifdef UNIT_TEST
#define local_variable static
#else
#define local_variable _Thread_local static
#endif

#ifdef DEBUG
	#define assert(x) if(!(x)) { __debugbreak(); }
#else
	#define assert(x)
#endif

#define kb(value) ((value) * 1024)
#define mb(value) (kb(value) * 1024)
#define gb(value) (mb(value) * 1024)

/* NOTE(cdecompilador): I pick this number since its unlikely to be used by anything and
 * easy to see in the debugger */
#define magic_debug_byte 0xCD

#define carray_size(array) (sizeof(array) / sizeof((array)[0]))
/* NOTE(cdecompilador): Usually standard libraries define them even though its not standard */
#ifndef min
	#define min(a, b) ((a) < (b) ? (a) : (b))
#endif
#ifndef max
	#define max(a, b) ((a) > (b) ? (a) : (b))
#endif


struct Xorshift32 { u32 state; };

func u32
xorshift32_next(Xorshift32 *rng)
{
	u32 x = rng->state;
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	rng->state = x;
	return x;
}

func f32
xorshift32_f32(Xorshift32 *rng)
{
	return (f32)(xorshift32_next(rng) & 0xFFFFFF) / (f32)0x1000000;
}

func f32
xorshift32_range(Xorshift32 *rng, f32 lo, f32 hi)
{
	return lo + xorshift32_f32(rng) * (hi - lo);
}

/* NOTE(cdecompilador): For arenas that can hold very heterogeneous data its a good pick since
 * it allows for SSE optimizations */
#define default_alignment 16

/* TODO(cdecompilador): Get this from the operating system since its not guaranteed, note
 * that this variable may only be defined once per unity build */
global_variable usize g_page_size = 4096;

func usize align_forward_usize(usize value, usize alignment);
func void * align_forward_ptr(void *raw_ptr, usize alignment);

struct Arena
{
    usize  reserved;
    usize  committed;
    usize  used;
    u8    *base_address;
#ifdef DEBUG
	/* NOTE(cdecompilador): (u32)-1 = no lane affinity, otherwise only this lane may push */
    u32    debug_owner_lane;
#endif
};

func void *_arena_push(Arena *arena, usize size, usize alignment, b32 clear_to_zero);

#define push_struct(arena, type)       ((type *)_arena_push(arena, sizeof(type), default_alignment, 1))
#define push_array(arena, type, count) ((type *)_arena_push(arena, (count) * sizeof(type), _Alignof(type), 1))

func void arena_clear(Arena *arena);


struct String8
{
	u8 *str;
	usize size;
};

struct String16
{
	u16 *str;
	usize size;
};

func String8 _push_stringf(Arena *arena, char *fmt, ...);
#define push_stringf(arena, fmt, ...) _push_stringf(arena, fmt, ##__VA_ARGS__)

/* NOTE(cdecompilador): annoying that i have to do this */
struct OS_Barrier
{
	u64 value;
};

struct OS_File
{
	u64 value;
};

struct OS_Mutex
{
	u64 value;
};

struct OS_CondVar
{
	u64 value;
};

/* Thread scoped operations  */

struct Temp_Arena
{
    Arena *arena;
    usize saved_used;
};

#define scratch_arena_count 4
#define scratch_arena_size mb(4)
#define max_broadcast_size kb(16)
func Temp_Arena temp_arena_get(Arena *arena);
func void temp_arena_release(Temp_Arena ta);
func void tc_initialize(u32 lane_index);
func Arena * tc_get_scratch_arena(void);
func void tc_release_scratch_arena(Arena *);
func void tc_lane_barrier_wait(void *broadcast_ptr, u64 broadcast_size, u64 broadcast_src_lane_index);

/* Atomic operations */
#define atomic_add_i64(ptr, val) _InterlockedExchangeAdd64((volatile i64*)(ptr), (val))
#define atomic_cas_ptr(ptr, expected, desired) \
    _InterlockedCompareExchangePointer((void *volatile *)(ptr), (desired), (expected))
#define atomic_add_u32(ptr, val) _InterlockedExchangeAdd((volatile long*)(ptr), (val))

func void lane_range(usize work_values_count, usize *range_start, usize *range_end);

#define stack_push_n(first, node, next) \
    ((node)->next = (first), (first) = (node))
#define stack_pop_n(first, next) \
    ((first) = (first)->next)
#define stack_push(first, node) stack_push_n(first, node, next)
#define stack_pop(first)         stack_pop_n(first, next)
#define queue_push_n(first, last, node, next) ((first) == 0 ? \
    ((first) = (last) = (node), (node)->next = 0) :           \
    ((last)->next = (node), (last) = (node), (node)->next = 0))

#define queue_pop_n(first, last, next) ((first) == (last) ? \
    (first) = (last) = 0 :    \
    ((first) = (first)->next))

#define queue_push(first, last, node) queue_push_n(first, last, node, next)
#define queue_pop(first, last)          queue_pop_n(first, last, next)

#define _check_nil(nil, p) ((p) == 0 || (p) == nil)
#define _set_nil(nil, p)   ((p) = nil)

#define ll_insert_npz(nil,f,l,p,n,next,prev) (_check_nil(nil,f) ? \
    ((f) = (l) = (n), _set_nil(nil,(n)->next), _set_nil(nil,(n)->prev)) : \
    _check_nil(nil,p) ? \
    ((n)->next = (f), (f)->prev = (n), (f) = (n), _set_nil(nil,(n)->prev)) : \
    ((p)==(l)) ? \
    ((l)->next = (n), (n)->prev = (l), (l) = (n), _set_nil(nil,(n)->next)) : \
    (((!_check_nil(nil,p) && _check_nil(nil,(p)->next)) ? (0) : ((p)->next->prev = (n))), \
     ((n)->next = (p)->next), ((p)->next = (n)), ((n)->prev = (p))))

#define ll_push_back_npz(nil,f,l,n,next,prev)   ll_insert_npz(nil,f,l,l,n,next,prev)
#define ll_push_front_npz(nil,f,l,n,next,prev)   ll_insert_npz(nil,l,f,f,n,prev,next)
#define ll_remove_npz(nil,f,l,n,next,prev) (((n) == (f) ? (f) = (n)->next : (0)), \
    ((n) == (l) ? (l) = (l)->prev : (0)), \
    (_check_nil(nil,(n)->prev) ? (0) : ((n)->prev->next = (n)->next)), \
    (_check_nil(nil,(n)->next) ? (0) : ((n)->next->prev = (n)->prev)))

#define ll_insert_np(f,l,p,n,next,prev)      ll_insert_npz(0,f,l,p,n,next,prev)
#define ll_push_back_np(f,l,n,next,prev)     ll_push_back_npz(0,f,l,n,next,prev)
#define ll_push_front_np(f,l,n,next,prev)    ll_push_front_npz(0,f,l,n,next,prev)
#define ll_remove_np(f,l,n,next,prev)        ll_remove_npz(0,f,l,n,next,prev)

#define ll_insert(f,l,p,n)      ll_insert_npz(0,f,l,p,n,next,prev)
#define ll_push_back(f,l,n)     ll_push_back_npz(0,f,l,n,next,prev)
#define ll_push_front(f,l,n)    ll_push_front_npz(0,f,l,n,next,prev)
#define ll_remove(f,l,n)        ll_remove_npz(0,f,l,n,next,prev)

#define big_arena_default_reserve mb(16)

/* NOTE(cdecompilador): Declared early so _arena_push can reference it for the
 * debug lane-affinity check. Defined properly in the thread-local section below. */
local_variable u32 l_lane_index = !0;

#ifdef DEBUG
void *g_big_arena_base_address = (void*)0x10000000000;
#else
void *g_big_arena_base_address = (void*)0; /* The os interprets this as random */
#endif

func void
mem_clear(void *src, usize size)
{
	assert(src != 0 && size != 0);
	for (u8 *ptr = (u8 *)src; ptr < (u8*)src + size; ptr++)
	{
#ifdef DEBUG
		*ptr = magic_debug_byte;
#else
		*ptr = 0;
#endif
	}
}

func void
mem_zero(void *src, usize size)
{
	assert(src != 0 && size != 0);
	for (u8 *ptr = (u8 *)src; ptr < (u8*)src + size; ptr++)
		*ptr = 0;
}

func void
mem_copy(void *dst, void *src, usize size)
{
	for (usize i = 0; i < size; i++)
		((u8 *)dst)[i] = ((u8 *)src)[i];
}

func b32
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

func usize
align_forward_usize(usize value, usize alignment)
{
    return (value + alignment - 1) & ~(alignment - 1);
}

func void *
align_forward_ptr(void *raw_ptr, usize alignment)
{
	return (void *)align_forward_usize((usize)raw_ptr, alignment);
}

func Arena
init_big_arena()
{
	Arena result = {0};

	/* NOTE(cdecompilador): Reserve the big chunk of memory and commit the first page */
	u8 *base = (u8 *)os_mem_reserve(g_big_arena_base_address, big_arena_default_reserve);

	os_mem_commit(base, g_page_size);
	result.base_address = base;
	result.reserved		= big_arena_default_reserve;
	result.committed    = g_page_size;

	/* NOTE(cdecompilador): If in debug mode and we have a fixed base address we increment it
	 * such that the next large arena doen't try to use it */
#ifdef DEBUG
	mem_clear(result.base_address, g_page_size);
	result.debug_owner_lane = (u32)-1;
	if (g_big_arena_base_address != 0) g_big_arena_base_address += big_arena_default_reserve;
#endif

	return result;
}

func void *
_arena_push(Arena *arena, usize size, usize alignment, b32 clear_to_zero)
{
#ifdef DEBUG
	if (arena->debug_owner_lane != (u32)-1 && arena->debug_owner_lane != l_lane_index)
	{
		Arena *scratch_arena = tc_get_scratch_arena();
		String8 msg = _push_stringf(scratch_arena, "Lane affinity violation: arena owned by lane %u32 but pushed from lane %u32\n", arena->debug_owner_lane, l_lane_index);
		os_con_write(msg);
		__debugbreak();
	}
#endif

	b32 is_big_arena = arena->reserved != arena->committed;

    usize aligned_used = align_forward_usize(arena->used, alignment);
    assert(aligned_used + size <= arena->reserved);

	if (is_big_arena)
	{
		/* Commitear más páginas si hace falta */
    	if (aligned_used + size > arena->committed)
    	{
    	    usize needed  = (aligned_used + size) - arena->committed;
    	    usize aligned_commit = align_forward_usize(needed, g_page_size);
    	    os_mem_commit(arena->base_address + arena->committed, aligned_commit);
#ifdef DEBUG
			mem_clear(arena->base_address + arena->committed, aligned_commit);
#endif
    	    arena->committed += aligned_commit;
    	}
	}
	else
	{
		if (aligned_used + size > arena->committed)
		{
			/* TODO(cdecompilador): incluir más información */
			os_con_write(S("Arena overflow\n"));
#ifdef DEBUG
			__debugbreak();
#else
			os_exit(1);
#endif
		}
	}

    void *result  = arena->base_address + aligned_used;
    arena->used   = aligned_used + size;

    if (clear_to_zero)
    {
        mem_zero(result, size);
    }

    return result;
}

func void
arena_clear(Arena *arena)
{
    arena->used = 0;
}

func Temp_Arena
temp_arena_get(Arena *arena)
{
    Temp_Arena ta;
    ta.arena      = arena;
    ta.saved_used = arena->used;
    return ta;
}

func void
temp_arena_release(Temp_Arena ta)
{
#ifdef DEBUG
	if (ta.arena->used > ta.saved_used)
		mem_clear(ta.arena->base_address + ta.saved_used, ta.arena->used - ta.saved_used);
#endif
    ta.arena->used = ta.saved_used;
}

/* Ring buffers */

struct Ring
{
	u8   *base_address;
	usize size;
	usize write_pos;
	usize read_pos;
};

struct GuardedRing
{
	Ring       ring;
	OS_Mutex   mutex;
	OS_CondVar cond_var;
};

func usize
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

func usize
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

func GuardedRing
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
func b32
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

func b32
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


/* Thread-local scratch arena system */
#define scratch_arena_count 4
#define scratch_arena_size mb(4)
#define max_broadcast_size kb(16)

local_variable Arena _l_scratch_arenas[scratch_arena_count];
local_variable b32 _l_in_use_arenas[scratch_arena_count];
/* NOTE(cdecompilador): l_lane_index declared at top of file for early use in _arena_push */
global_variable void *g_broadcast_memory;
global_variable OS_Barrier g_barrier;
global_variable u32 g_lane_count;

#define get_scratch()			 temp_arena_get(tc_get_scratch_arena())
#define release_scratch(scratch) do { temp_arena_release(scratch); tc_release_scratch_arena(scratch.arena); } while (0)

#define lane_index() l_lane_index
#define lane_sync() tc_lane_barrier_wait(0, 0, 0)
#define lane_count() g_lane_count
#define lane_sync_u64(ptr, src_lane_index) tc_lane_barrier_wait((ptr), sizeof(u64), (src_lane_index))
#define lane_sync_ptr(ptr, src_lane_index) tc_lane_barrier_wait((ptr), sizeof(*(ptr)), (src_lane_index))

/* NOTE(cdecompilador): useful function to distribute splitable loads of work between lanes */
func void lane_range(usize work_values_count, usize *range_start, usize *range_end)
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

func void
tc_initialize(u32 lane_index)
{
    /* NOTE(cdecompilador): Allocate first arena and broadcast memory on it, the rest
	 * will be lazy initialized */
    Arena bootstrap = {0};
	bootstrap.committed = scratch_arena_size;
	bootstrap.reserved  = scratch_arena_size;
	bootstrap.base_address = os_mem_reserve(0, scratch_arena_size);
	os_mem_commit(bootstrap.base_address, scratch_arena_size);
    _l_scratch_arenas[0] = bootstrap;

	l_lane_index = lane_index;
}

func Arena *
tc_get_scratch_arena()
{
	for (i32 arena_index = 0; arena_index < scratch_arena_count; arena_index++)
	{
		if (!_l_in_use_arenas[arena_index]) {
			if (_l_scratch_arenas[arena_index].base_address == 0)
			{
				Arena arena = {0};
				arena.committed = scratch_arena_size;
				arena.reserved  = scratch_arena_size;
				arena.base_address = os_mem_reserve(0, scratch_arena_size);
				os_mem_commit(arena.base_address, scratch_arena_size);
				_l_scratch_arenas[arena_index] = arena;
			}

			_l_in_use_arenas[arena_index] = 1;
#ifdef DEBUG
			_l_scratch_arenas[arena_index].debug_owner_lane = l_lane_index;
#endif
			return &_l_scratch_arenas[arena_index];
		}
	}

#ifdef DEBUG
	/* TODO(cdecompilador): Include the thread name and more information */
	os_con_write(S("Limit of scratch arenas reached\n"));
	__debugbreak();
#endif

	return &_l_scratch_arenas[0];
}

func void
tc_release_scratch_arena(Arena *scratch)
{
	b32 found = 0;
	for (i32 arena_index = 0; arena_index < scratch_arena_count; arena_index++)
	{
		if (&_l_scratch_arenas[arena_index] == scratch) {
			_l_in_use_arenas[arena_index] = 0;
			found = 1;
			break;
		}
	}

#ifdef DEBUG
	if (!found) {
		/* TODO(cdecompilador): Include the thread name and more information */
		os_con_write(S("Tried to release an already released scratch\n"));
		__debugbreak();
	}
#else
	(void)found;
#endif
}

func void
tc_lane_barrier_wait(void *broadcast_ptr, u64 broadcast_size, u64 broadcast_src_lane_index)
{
	assert(broadcast_size <= max_broadcast_size);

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

func String8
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

func void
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

func String16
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

/* TODO(yago.aispuro): Try to not depend on C standard libarary until i check it doesn't bloat 
 * inlcuding the header for this */
typedef __builtin_va_list _va_list;
#define _va_start(v, l) __builtin_va_start(v, l)
#define _va_end(v)      __builtin_va_end(v)
#define _va_arg(v, T)   __builtin_va_arg(v, T)

func b32
_fmt_match(char **p, char *kw)
{
	char *a = *p, *b = kw;
	while (*b && *a == *b) { a++; b++; }
	if (!*b) { *p = a; return 1; }
	return 0;
}

func void
_push_str_u64(Arena *arena, u64 val)
{
	if (val == 0) { push_array(arena, u8, 1)[0] = '0'; return; }
	u8 tmp[20]; u32 n = 0;
	for (; val > 0; val /= 10) tmp[n++] = (u8)('0' + val % 10);
	u8 *out = push_array(arena, u8, n);
	for (u32 i = 0; i < n; i++) out[i] = tmp[n - 1 - i];
}

func void
_push_str_i64(Arena *arena, i64 val)
{
	if (val < 0) { push_array(arena, u8, 1)[0] = '-'; _push_str_u64(arena, (u64)-val); }
	else _push_str_u64(arena, (u64)val);
}

func void
_push_str_codepoint(Arena *arena, u32 cp)
{
	if      (cp < 0x80)    { push_array(arena, u8, 1)[0] = (u8)cp; }
	else if (cp < 0x800)   { u8 *b = push_array(arena, u8, 2); b[0]=(u8)(0xC0|(cp>>6));  b[1]=(u8)(0x80|(cp&0x3F)); }
	else if (cp < 0x10000) { u8 *b = push_array(arena, u8, 3); b[0]=(u8)(0xE0|(cp>>12)); b[1]=(u8)(0x80|((cp>>6)&0x3F));  b[2]=(u8)(0x80|(cp&0x3F)); }
	else                   { u8 *b = push_array(arena, u8, 4); b[0]=(u8)(0xF0|(cp>>18)); b[1]=(u8)(0x80|((cp>>12)&0x3F)); b[2]=(u8)(0x80|((cp>>6)&0x3F)); b[3]=(u8)(0x80|(cp&0x3F)); }
}

func String8
_push_string(Arena *arena, char *str)
{
	usize len = 0;
	for (char *p = str; *p; p++) len++;
	u8 *out = push_array(arena, u8, len);
	for (usize i = 0; i < len; i++) out[i] = (u8)str[i];
	return (struct String8){out, len};
}

func String8
push_stringf(Arena *arena, char *fmt, ...)
{
	Temp_Arena scratch = get_scratch();
	Arena *t = scratch.arena;
	usize base = t->used;

	_va_list ap;
	_va_start(ap, fmt);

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
				for (usize i = 0; i < len; i++) out[i] = ptr[i];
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
			else if (_fmt_match(&p, "b32"))
			{
				b32 v = _va_arg(ap, b32);
				char *s = v ? "true" : "false";
				for (; *s; s++) push_array(t, u8, 1)[0] = (u8)*s;
			}
			else if (_fmt_match(&p, "c"))  _push_str_codepoint(t, _va_arg(ap, u32));
			else if (_fmt_match(&p, "s"))
			{
				char *s = _va_arg(ap, char *);
				for (; *s; s++) push_array(t, u8, 1)[0] = (u8)*s;
			}
			else push_array(t, u8, 1)[0] = '%';
		}
		else
		{
			push_array(t, u8, 1)[0] = (u8)*p++;
		}
	}

	_va_end(ap);

	usize len = t->used - base;
	u8 *buf   = t->base_address + base;
	u8 *out   = push_array(arena, u8, len);
	for (usize i = 0; i < len; i++) out[i] = buf[i];

	release_scratch(scratch);
	return (String8){out, len};
}

struct Vec2F32
{
	float x;
	float y;
};

struct Vec4F32
{
	float x;
	float y;
	float z;
	float w;
};

struct Rng2F32
{
	Vec2F32 min;
	Vec2F32 max;
};

struct RectU16 { u16 x, y, w, h; };
struct RectU32 { u32 x, y, w, h; };

struct Set
{
	u64 *slots;
	u32  cap;
	u32  count;
};

struct Mat3x3F32
{
	float v[3][3];
};

func Vec2F32
v2f(float x, float y)
{
	Vec2F32 r;
	r.x = x;
	r.y = y;
	return r;
}

func Vec4F32
v4f(float x, float y, float z, float w)
{
	Vec4F32 r;
	r.x = x;
	r.y = y;
	r.z = z;
	r.w = w;
	return r;
}

func Vec4F32
v4f_0(void)
{
	return v4f(0.f, 0.f, 0.f, 0.f);
}

func Rng2F32
rng2f(Vec2F32 mn, Vec2F32 mx)
{
	Rng2F32 r;
	r.min = mn;
	r.max = mx;
	return r;
}

struct Vec2S32 { i32 x; i32 y; };
struct Rng2S32 { Vec2S32 min; Vec2S32 max; };

func Vec2S32
v2s32(i32 x, i32 y)
{
	Vec2S32 v;
	v.x = x;
	v.y = y;
	return v;
}

func Rng2S32
rng2s32(Vec2S32 mn, Vec2S32 mx)
{
	Rng2S32 r;
	r.min = mn;
	r.max = mx;
	return r;
}

func Mat3x3F32
mat3x3f_identity(void)
{
	Mat3x3F32 r = {0};
	r.v[0][0] = 1.f;
	r.v[1][1] = 1.f;
	r.v[2][2] = 1.f;
	return r;
}

func Mat3x3F32
mat3x3f_mul(Mat3x3F32 a, Mat3x3F32 b)
{
	Mat3x3F32 r = {0};
	for (u32 row = 0; row < 3; row++)
		for (u32 col = 0; col < 3; col++)
			for (u32 k = 0; k < 3; k++)
				r.v[row][col] += a.v[row][k] * b.v[k][col];
	return r;
}

struct Mat4x4F32
{
	float v[4][4];
};

func Mat4x4F32
mat4x4f_identity(void)
{
	Mat4x4F32 r = {0};
	r.v[0][0] = 1.f;
	r.v[1][1] = 1.f;
	r.v[2][2] = 1.f;
	r.v[3][3] = 1.f;
	return r;
}

func Mat4x4F32
mat4x4f_mul(Mat4x4F32 a, Mat4x4F32 b)
{
	Mat4x4F32 r = {0};
	for (u32 row = 0; row < 4; row++)
		for (u32 col = 0; col < 4; col++)
			for (u32 k = 0; k < 4; k++)
				r.v[row][col] += a.v[row][k] * b.v[k][col];
	return r;
}

func Vec4F32
mat4x4f_mul_v4f(Mat4x4F32 m, Vec4F32 v)
{
	Vec4F32 r;
	r.x = m.v[0][0]*v.x + m.v[0][1]*v.y + m.v[0][2]*v.z + m.v[0][3]*v.w;
	r.y = m.v[1][0]*v.x + m.v[1][1]*v.y + m.v[1][2]*v.z + m.v[1][3]*v.w;
	r.z = m.v[2][0]*v.x + m.v[2][1]*v.y + m.v[2][2]*v.z + m.v[2][3]*v.w;
	r.w = m.v[3][0]*v.x + m.v[3][1]*v.y + m.v[3][2]*v.z + m.v[3][3]*v.w;
	return r;
}

func u32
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

func Rng2F32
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

func Set
set_make(Arena *arena, u32 cap)
{
	Set s;
	s.slots = push_array(arena, u64, cap);
	s.cap   = cap;
	s.count = 0;
	return s;
}

func b32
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

func b32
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
