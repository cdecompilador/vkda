#pragma once

/*
 * arena related operations
 */

typedef u32 ArenaFlags;
enum
{
	ArenaFlag_NoChain = (1 << 0),
};

struct ArenaParams
{
	ArenaFlags flags;
	usize reserve_size;
	usize commit_size;
	void *optional_backing_buffer;
	void *fixed_base_address;
	String8 name;
};
typedef struct ArenaParams ArenaParams;

struct Arena
{
	/* NOTE(yago.aispuro): linked list like ds in case there is a chain of arenas */
	struct Arena *prev;
	struct Arena *tail;

	/* NOTE(yago.aispuro): values to know how to operate with the arena and to inherit for next
	 * blocks if chaining is enabled */
	ArenaFlags flags;
	usize reserve_size;
	usize commit_size;

	/* NOTE(yago.aispuro): may be useful in memory usage visualizations */
	String8 name;

	usize  reserved;
	usize  committed;
	usize  used;
	u8    *base_address;
#ifdef DEBUG
	/* NOTE(cdecompilador): (u32)-1 = no lane affinity, otherwise only this lane may push */
	u32    debug_owner_lane;
#endif
};
typedef struct Arena Arena;

#define arena_header_size 128
_Static_assert(sizeof(Arena) <= arena_header_size, "struct Arena too big for self-insert");

/* NOTE(cdecompilador): For arenas that can hold very heterogeneous data its a good pick since
 * it allows for SSE optimizations */
#define default_alignment 16

global_variable usize      arena_default_reserve_size = mb(64);
global_variable usize      arena_default_commit_size  = kb(64);
global_variable ArenaFlags arena_default_flags        = 0;

root_function Arena *_arena_alloc(ArenaParams *params);
/* NOTE(yago.aispuro): if chaining is enabled the reserve size is more of a lower bound hint, if
 * more space is needed for a new array / struct it will reserve more */
#define arena_alloc(...) _arena_alloc(&(ArenaParams){ \
	.reserve_size = arena_default_reserve_size,       \
	.commit_size  = arena_default_commit_size,        \
	.flags        = arena_default_flags,              \
	__VA_ARGS__ })

root_function void *_arena_push(Arena *arena, usize size, usize alignment, b32 clear_to_zero);
#define push_struct(arena, type)       ((type *)_arena_push(arena, sizeof(type), default_alignment, 1))
#define push_array(arena, type, count) ((type *)_arena_push(arena, (count) * sizeof(type), _Alignof(type), 1))

root_function void arena_clear(Arena *arena);
root_function void arena_release(Arena *arena);

struct Temp_Arena
{
	Arena *arena;
	Arena *saved_tail;
	usize  saved_used;
};
typedef struct Temp_Arena Temp_Arena;

root_function Temp_Arena temp_arena_get(Arena *arena);
root_function void temp_arena_release(Temp_Arena ta);
