#pragma once

#include "../base/base.h"

#ifdef VKDA_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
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
	OS_Event_Kind_KeyPress,
	OS_Event_Kind_KeyRelease,
	OS_Event_Kind_Text,
	OS_Event_Kind_MouseMove,
	OS_Event_Kind_MousePress,
	OS_Event_Kind_MouseRelease,
	OS_Event_Kind_MouseScroll,
	OS_Event_Kind_MouseLeave,
};
typedef enum OS_Event_Kind OS_Event_Kind;

enum OS_Key
{
	OS_Key_None,

	OS_Key_A, OS_Key_B, OS_Key_C, OS_Key_D, OS_Key_E, OS_Key_F, OS_Key_G,
	OS_Key_H, OS_Key_I, OS_Key_J, OS_Key_K, OS_Key_L, OS_Key_M, OS_Key_N,
	OS_Key_O, OS_Key_P, OS_Key_Q, OS_Key_R, OS_Key_S, OS_Key_T, OS_Key_U,
	OS_Key_V, OS_Key_W, OS_Key_X, OS_Key_Y, OS_Key_Z,

	OS_Key_0, OS_Key_1, OS_Key_2, OS_Key_3, OS_Key_4,
	OS_Key_5, OS_Key_6, OS_Key_7, OS_Key_8, OS_Key_9,

	OS_Key_F1, OS_Key_F2,  OS_Key_F3,  OS_Key_F4,  OS_Key_F5,  OS_Key_F6,
	OS_Key_F7, OS_Key_F8,  OS_Key_F9,  OS_Key_F10, OS_Key_F11, OS_Key_F12,

	OS_Key_Space, OS_Key_Enter, OS_Key_Tab, OS_Key_Backspace, OS_Key_Escape,
	OS_Key_Insert, OS_Key_Delete, OS_Key_Home, OS_Key_End,
	OS_Key_PageUp, OS_Key_PageDown,
	OS_Key_Left, OS_Key_Right, OS_Key_Up, OS_Key_Down,

	OS_Key_Minus, OS_Key_Equal, OS_Key_LeftBracket, OS_Key_RightBracket,
	OS_Key_Backslash, OS_Key_Semicolon, OS_Key_Apostrophe, OS_Key_Comma,
	OS_Key_Period, OS_Key_Slash, OS_Key_Grave,

	OS_Key_LeftShift, OS_Key_RightShift,
	OS_Key_LeftCtrl,  OS_Key_RightCtrl,
	OS_Key_LeftAlt,   OS_Key_RightAlt,
	OS_Key_LeftSuper, OS_Key_RightSuper,
	OS_Key_Menu,

	OS_Key_CapsLock, OS_Key_NumLock, OS_Key_ScrollLock,
	OS_Key_PrintScreen, OS_Key_Pause,

	OS_Key_Numpad0, OS_Key_Numpad1, OS_Key_Numpad2, OS_Key_Numpad3, OS_Key_Numpad4,
	OS_Key_Numpad5, OS_Key_Numpad6, OS_Key_Numpad7, OS_Key_Numpad8, OS_Key_Numpad9,
	OS_Key_NumpadDecimal, OS_Key_NumpadDivide, OS_Key_NumpadMultiply,
	OS_Key_NumpadSubtract, OS_Key_NumpadAdd, OS_Key_NumpadEnter,

	OS_Key_COUNT,
};
typedef enum OS_Key OS_Key;

enum OS_Modifier
{
	OS_Modifier_Shift = (1 << 0),
	OS_Modifier_Ctrl  = (1 << 1),
	OS_Modifier_Alt   = (1 << 2),
	OS_Modifier_Super = (1 << 3),
};
typedef enum OS_Modifier OS_Modifier;

enum OS_MouseButton
{
	OS_MouseButton_Left,
	OS_MouseButton_Right,
	OS_MouseButton_Middle,
	OS_MouseButton_X1,
	OS_MouseButton_X2,
	OS_MouseButton_COUNT,
};
typedef enum OS_MouseButton OS_MouseButton;

struct OS_Event
{
	OS_Event_Kind kind;

	u32 width;
	u32 height;
	b32 focused;

	OS_Key key;
	u32    modifiers;
	u32    repeat_count;
	b32    is_repeat;

	u32 codepoint;

	Vec2F32        mouse_position;
	Vec2F32        mouse_delta;
	Vec2F32        scroll;
	OS_MouseButton mouse_button;
	b32            is_double_click;
};
typedef struct OS_Event OS_Event;

struct OS_Input_State
{
	Vec2F32 mouse_position;
	u32     mouse_button_mask;
	u32     modifiers;
	b32     mouse_in_window;
};
typedef struct OS_Input_State OS_Input_State;

root_function void os_window_open(String8 title);
root_function void os_window_set_title(String8 title);
root_function void os_window_poll_events(Arena *arena, OS_Event **events_out,
                                         u32 *event_count_out);
root_function b32  os_window_should_close(void);

/*
 * input
 */

root_function OS_Input_State os_input_state(void);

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
