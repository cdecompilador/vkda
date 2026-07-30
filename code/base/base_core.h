#pragma once

#include <stdint.h>
#ifndef UNIT_TEST
#include <intrin.h>
#endif

/*
 * base macros and types
 */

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

/* NOTE(cdecompilador): the main difference between a normal function a root_function creates
 * a conctract that it will not create breaking changes in signature */
#define internal_function static
#define root_function extern

#define global_variable static
#ifdef UNIT_TEST
#define local_variable static
#else
#define local_variable _Thread_local static
#endif

#ifdef VKDA_WIN
	#define break_debugger() __debugbreak()
#else
	#define break_debugger() (*(volatile int *)0 = 0)
#endif

#define unused(x) (void)(x)

/* NOTE(yago.aispuro): assert_always no puede alocar, se usa dentro de _arena_push y la version
 * con mensaje llamaria a push_stringf -> push_array -> _arena_push, recursion infinita */
#define assert_always(x) do { if (!(x)) { break_debugger(); os_exit(1); } } while (0)
#ifdef DEBUG
	#define assert(x) do { if (!(x)) { \
		os_con_write(push_stringf(get_scratch().arena, "assertion failed %cstr:%u32\n", __FILE__, __LINE__)); \
		break_debugger(); os_exit(1); } } while (0)
#else
	#define assert(x) do { (void)sizeof(x); } while (0)
#endif

#define todo(...) break_debugger()
#define invalid_path(...) break_debugger()

#ifdef _MSC_VER
	#define unreachable __assume(0)
#else
	#define unreachable __builtin_unreachable()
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

/*
 * Atomic operations
 */

#define atomic_add_i64(ptr, val) _InterlockedExchangeAdd64((volatile i64*)(ptr), (val))
#define atomic_cas_ptr(ptr, expected, desired) \
    _InterlockedCompareExchangePointer((void *volatile *)(ptr), (desired), (expected))
#define atomic_add_u32(ptr, val) _InterlockedExchangeAdd((volatile long*)(ptr), (val))

/*
 * data structures
 */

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

/*
 * Address sanitizer
 */

#if defined(__SANITIZE_ADDRESS__)
#  define ASAN_ENABLED 1
#elif defined(__has_feature)
#  if __has_feature(address_sanitizer)
#    define ASAN_ENABLED 1
#  endif
#endif

#ifdef ASAN_ENABLED
#  include <sanitizer/asan_interface.h>
#  define asan_poison_memory_region(addr, size)   ASAN_POISON_MEMORY_REGION((addr), (size))
#  define asan_unpoison_memory_region(addr, size) ASAN_UNPOISON_MEMORY_REGION((addr), (size))
#  define asan_is_poisoned(addr, size) (__asan_region_is_poisoned((addr), (size)) != 0)
#else
#  define asan_poison_memory_region(addr, size)   ((void)(addr), (void)(size))
#  define asan_unpoison_memory_region(addr, size) ((void)(addr), (void)(size))
#  define asan_is_poisoned(addr, size) ((void)(addr), (void)(size), 0)
#endif

#define no_asan __attribute__((no_sanitize("address")))

/*
 * varargs
 */

/* TODO(yago.aispuro): Try to not depend on C standard libarary until i check it doesn't bloat
 * inlcuding the header for this */
typedef __builtin_va_list _va_list;
#define _va_start(v, l) __builtin_va_start(v, l)
#define _va_end(v)      __builtin_va_end(v)
#define _va_arg(v, T)   __builtin_va_arg(v, T)

/*
 * Strings
 */

struct String8
{
	u8 *str;
	usize size;
};
typedef struct String8 String8;

struct String16
{
	u16 *str;
	usize size;
};
typedef struct String16 String16;

#ifdef DEBUG
#  define dbg(...) os_con_write(push_stringf(get_scratch().arena, __VA_ARGS__))
#else
#  define dbg(...) ((void)0)
#endif
