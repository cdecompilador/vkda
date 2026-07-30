#pragma once

#include "base_core.h"

#define XXH_INLINE_ALL
#include "../../third_party/xxHash/xxhash.h"

#include "base_arena.h"
#include "base_string.h"
#include "base_math.h"

/*
 * memory related operations
 */

root_function usize align_forward_usize(usize value, usize alignment);
root_function void *align_forward_ptr(void *raw_ptr, usize alignment);

/* NOTE(cdecompilador): mem_clear rellena con magic_debug_byte en DEBUG para que la basura sea
 * obvia en el debugger, en release es un mem_zero normal */
root_function void mem_clear(void *dst, usize size);
root_function void mem_zero(void *dst, usize size);
root_function void mem_copy(void *dst, void *src, usize size);
root_function void mem_move(void *dst, void *src, usize size);
root_function b32  mem_match(void *_a, void *_b, usize len);

#define mem_copy_struct(dst, src) mem_copy((dst), (src), sizeof(*(dst)))
#define mem_copy_array(dst, src)  mem_copy((dst), (src), sizeof(src))
#define mem_zero_struct(ptr)      mem_zero((ptr), sizeof(*(ptr)))
#define mem_zero_array(arr)       mem_zero((arr), sizeof(arr))

/* TODO(cdecompilador): Get this from the operating system since its not guaranteed, note
 * that this variable may only be defined once per unity build */
global_variable usize g_page_size = 4096;

/*
 * random number generation
 */

/* NOTE(cdecompilador): simple and fast random number generator for testing / benching, no crypto */
struct Xorshift32
{
	u32 state;
};
typedef struct Xorshift32 Xorshift32;

root_function u32 xorshift32_next(Xorshift32 *rng);
root_function f32 xorshift32_f32(Xorshift32 *rng);
root_function f32 xorshift32_range(Xorshift32 *rng, f32 lo, f32 hi);

/*
 * opaque os handles
 */

/* NOTE(cdecompilador): annoying that i have to do this */
struct OS_Barrier { u64 value; };
typedef struct OS_Barrier OS_Barrier;

struct OS_File { u64 value; };
typedef struct OS_File OS_File;

struct OS_Mutex { u64 value; };
typedef struct OS_Mutex OS_Mutex;

struct OS_CondVar { u64 value; };
typedef struct OS_CondVar OS_CondVar;

/*
 * ring buffers
 */

struct Ring
{
	u8   *base_address;
	usize size;
	usize write_pos;
	usize read_pos;
};
typedef struct Ring Ring;

struct GuardedRing
{
	Ring       ring;
	OS_Mutex   mutex;
	OS_CondVar cond_var;
};
typedef struct GuardedRing GuardedRing;

root_function usize wrapped_write(u8 *ring_base_address, usize ring_size, usize ring_pos,
                                  void *src_data, usize src_data_size);
root_function usize wrapped_read(u8 *ring_base_address, usize ring_size, usize ring_pos,
                                 void *dst_data, usize read_size);
root_function GuardedRing guarded_ring_make(u8 *base_address, usize size);
root_function b32 guarded_ring_push_or_wait(GuardedRing *guarded_ring, void *message,
                                            usize message_size, u32 timeout_ms);
root_function b32 guarded_ring_pop_or_wait(GuardedRing *guarded_ring, void *message_out,
                                           usize message_out_size, u32 timeout_ms);

/*
 * thread context operations & scratch arenas
 */

#define scratch_arena_count 4
#define scratch_arena_size mb(4)
#define max_broadcast_size kb(16)

/* NOTE(cdecompilador): Declared early so _arena_push can reference it for the
 * debug lane-affinity check */
local_variable u32 l_lane_index = !0;

root_function void tc_initialize(u32 lane_index);
root_function Arena *tc_get_scratch_arena(void);
root_function void tc_release_scratch_arena(Arena *scratch);
root_function void tc_lane_barrier_wait(void *broadcast_ptr, u64 broadcast_size,
                                        u64 broadcast_src_lane_index);
root_function void lane_range(usize work_values_count, usize *range_start, usize *range_end);

#define get_scratch()			 temp_arena_get(tc_get_scratch_arena())
#define release_scratch(scratch) do { temp_arena_release(scratch); tc_release_scratch_arena(scratch.arena); } while (0)

#define lane_index() l_lane_index
#define lane_sync() tc_lane_barrier_wait(0, 0, 0)
#define lane_count() g_lane_count
#define lane_sync_u64(ptr, src_lane_index) tc_lane_barrier_wait((ptr), sizeof(u64), (src_lane_index))
#define lane_sync_ptr(ptr, src_lane_index) tc_lane_barrier_wait((ptr), sizeof(*(ptr)), (src_lane_index))

/*
 * hash set
 */

struct Set
{
	u64 *slots;
	u32  cap;
	u32  count;
};
typedef struct Set Set;

root_function Set set_make(Arena *arena, u32 cap);
root_function b32 set_insert(Set *s, u64 key);
root_function b32 set_contains(Set *s, u64 key);
