#pragma once

#include "../base/base.h"

#ifdef VKDA_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

/*
 * timing
 */

root_function u64 os_get_ticks(void);
root_function u64 os_get_ns(void);
root_function f64 os_get_ms(void);
root_function f64 os_get_s(void);

/*
 * console
 */

root_function void os_con_write(String8 text);
root_function void os_con_write_u8(u8 number);
root_function void os_con_write_u16(u16 number);
root_function void os_con_write_u32(u32 number);
root_function void os_con_write_u64(u64 number);

/*
 * memory
 */

root_function void *os_mem_reserve(void *base_address, usize size);
root_function b32   os_mem_commit(void *base_address, usize size);
root_function void  os_mem_release(void *address, usize size);

/*
 * process
 */

root_function void os_parse_cmdline(Arena *arena, char ***argument_list_out,
                                    usize *argument_list_len_out);
root_function void os_sleep_ms(u32 ms);
root_function void os_exit(u64 code);

/*
 * synchronization
 */

root_function OS_Barrier os_barrier_alloc(u64 count);
root_function void       os_barrier_wait(OS_Barrier barrier);
root_function void       os_barrier_release(OS_Barrier barrier);

root_function OS_Mutex os_mutex_alloc(void);
root_function void     os_mutex_take(OS_Mutex mutex);
root_function void     os_mutex_drop(OS_Mutex mutex);

root_function OS_CondVar os_cond_var_alloc(void);
root_function b32        os_cond_var_wait(OS_CondVar cond_var, OS_Mutex mutex, u32 timeout_ms);
root_function void       os_cond_var_broadcast(OS_CondVar cond_var);

/*
 * files
 */

root_function OS_File os_file_open(const char *path);
root_function u64     os_file_size(OS_File file);
root_function void    os_file_read_at(OS_File file, u64 offset, u64 size, void *dest);
root_function void    os_file_close(OS_File file);

/*
 * window
 */

enum OS_Event_Kind
{
	OS_Event_Kind_None,
	OS_Event_Kind_WindowClose,
	OS_Event_Kind_WindowResize,
	OS_Event_Kind_WindowFocus,
	OS_Event_Kind_WindowRepaint,
};
typedef enum OS_Event_Kind OS_Event_Kind;

struct OS_Event
{
	OS_Event_Kind kind;
	u32 width;
	u32 height;
	b32 focused;
};
typedef struct OS_Event OS_Event;

root_function void os_window_open(String8 title);
root_function void os_window_set_title(String8 title);
root_function void os_window_poll_events(Arena *arena, OS_Event **events_out,
                                         u32 *event_count_out);
root_function b32  os_window_should_close(void);

#ifdef VKDA_WIN

typedef BOOL (WINAPI *InitializeSynchronizationBarrier_t)(LPSYNCHRONIZATION_BARRIER, LONG, LONG);
typedef BOOL (WINAPI *EnterSynchronizationBarrier_t)(LPSYNCHRONIZATION_BARRIER, DWORD);
typedef BOOL (WINAPI *DeleteSynchronizationBarrier_t)(LPSYNCHRONIZATION_BARRIER);

struct Win32_Legacy_Barrier
{
	CRITICAL_SECTION cs;
	CONDITION_VARIABLE cv;
	LONG total_count;
	LONG waiting_count;
	LONG generation;
};
typedef struct Win32_Legacy_Barrier Win32_Legacy_Barrier;

struct Win32_Entity
{
	SYNCHRONIZATION_BARRIER native_barrier;
	Win32_Legacy_Barrier legacy_barrier;
	CRITICAL_SECTION mutex;
	CONDITION_VARIABLE cond_var;
	HANDLE hFile;
	HWND hwnd;
	b32 is_win7;
};
typedef struct Win32_Entity Win32_Entity;

struct Arg_Node
{
	char *argument;
	struct Arg_Node *next;
};
typedef struct Arg_Node Arg_Node;

/* NOTE(yago.aispuro): definido a mano porque las funciones de barrera se resuelven por
 * GetProcAddress para tolerar Win7, y no queremos depender de la versión del SDK */
#ifndef SYNCHRONIZATION_BARRIER_FLAGS_BLOCK_ONLY
	#define SYNCHRONIZATION_BARRIER_FLAGS_BLOCK_ONLY 0x01
#endif

root_function void           os_win32_initialize(void);
root_function Win32_Entity  *os_window_get_handle(void);

#endif
