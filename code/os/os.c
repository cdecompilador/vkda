global_variable u64 g_os_ticks_freq;
global_variable u64 g_os_ticks_start;

func u64
os_get_ns(void)
{
	u64 elapsed = os_get_ticks() - g_os_ticks_start;
	return elapsed * 1000000000ULL / g_os_ticks_freq;
}

func f64
os_get_ms(void)
{
	u64 elapsed = os_get_ticks() - g_os_ticks_start;
	return (f64)elapsed * 1000.0 / (f64)g_os_ticks_freq;
}

func f64
os_get_s(void)
{
	u64 elapsed = os_get_ticks() - g_os_ticks_start;
	return (f64)elapsed / (f64)g_os_ticks_freq;
}

func void
_os_con_write_number(void *ptr, u32 bits)
{
	char buffer[21]; /* no 64 bits number has more than 21 digits in base10 */
	usize buffer_index = 20;
	buffer[buffer_index] = '\0';
	u64 value = 0;
	switch (bits)
	{
	case 8: value = *(u8 *)ptr; break;
	case 16: value = *(u16 *)ptr; break;
	case 32: value = *(u32 *)ptr; break;
	case 64: value = *(u64 *)ptr; break;
	default:
#ifdef DEBUG
		os_con_write(S("Invalid number of bits to _os_con_write_number\n"));
		__debugbreak();
#else
		value = *(u64 *)ptr; break;
#endif
	}

	if (value == 0)
	{
		buffer[--buffer_index] = '0';
	}
	else
	{
		while (value > 0)
		{
			buffer[--buffer_index] = '0' + (value % 10);
			value /= 10;
		}
	}

	String8 str = {(u8*)&buffer[buffer_index], 20 - buffer_index};
	os_con_write(str);
}

func void os_con_write_u8(u8 number) { _os_con_write_number(&number, 8); }
func void os_con_write_u16(u16 number) { _os_con_write_number(&number, 16); }
func void os_con_write_u32(u32 number) { _os_con_write_number(&number, 32); }
func void os_con_write_u64(u64 number) { _os_con_write_number(&number, 64); }

enum OS_Event_Kind
{
	OS_Event_Kind_None,
	OS_Event_Kind_WindowClose,
	OS_Event_Kind_WindowResize,
	OS_Event_Kind_WindowFocus,
	OS_Event_Kind_WindowRepaint,
};

struct OS_Event
{
	OS_Event_Kind kind;
	u32 width;
	u32 height;
	b32 focused;
};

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

/* NOTE(yago.aispuro): definido a mano porque las funciones de barrera se resuelven por
 * GetProcAddress para tolerar Win7, y no queremos depender de la versión del SDK */
#ifndef SYNCHRONIZATION_BARRIER_FLAGS_BLOCK_ONLY
	#define SYNCHRONIZATION_BARRIER_FLAGS_BLOCK_ONLY 0x01
#endif

/* TODO(cdecompilador): Implement a free list for g_win32_arena or implement the EntityPool
 * abstraction to enforce an arena of just 1 same size struct */
global_variable Arena g_win32_arena;
global_variable CRITICAL_SECTION g_win32_entity_mutex;

global_variable Win32_Entity *g_win32_window_entity;
global_variable b32 g_win32_window_should_close;

#define OS_EVENT_QUEUE_CAP 64
global_variable OS_Event g_win32_event_queue[OS_EVENT_QUEUE_CAP];
global_variable u32 g_win32_event_queue_count;

func BOOL WINAPI
legacy_barrier_init(LPSYNCHRONIZATION_BARRIER barrier_storage, LONG count, LONG spin_count)
{
	(void)spin_count;
	Win32_Legacy_Barrier *legacy_barrier = (Win32_Legacy_Barrier *)barrier_storage;
	InitializeCriticalSection(&legacy_barrier->cs);
	InitializeConditionVariable(&legacy_barrier->cv);
	legacy_barrier->total_count = count;
	legacy_barrier->waiting_count = 0;
	legacy_barrier->generation = 0;
	return TRUE;
}

func BOOL WINAPI
legacy_barrier_enter(LPSYNCHRONIZATION_BARRIER barrier_storage, DWORD flags)
{
	(void)flags;
	Win32_Legacy_Barrier *legacy_barrier = (Win32_Legacy_Barrier *)barrier_storage;
	EnterCriticalSection(&legacy_barrier->cs);
	LONG current_gen = legacy_barrier->generation;
	legacy_barrier->waiting_count++;
	if (legacy_barrier->waiting_count >= legacy_barrier->total_count)
	{
		legacy_barrier->waiting_count = 0;
		legacy_barrier->generation++;
		WakeAllConditionVariable(&legacy_barrier->cv);
		LeaveCriticalSection(&legacy_barrier->cs);
		return TRUE;
	}
	while (legacy_barrier->generation == current_gen)
		SleepConditionVariableCS(&legacy_barrier->cv, &legacy_barrier->cs, INFINITE);
	LeaveCriticalSection(&legacy_barrier->cs);
	return FALSE;
}

func BOOL WINAPI
legacy_barrier_delete(LPSYNCHRONIZATION_BARRIER barrier_storage)
{
	Win32_Legacy_Barrier *legacy_barrier = (Win32_Legacy_Barrier *)barrier_storage;
	DeleteCriticalSection(&legacy_barrier->cs);
	return TRUE;
}

global_variable b32 g_win32_legacy_barrier = 1;
global_variable InitializeSynchronizationBarrier_t win32_barrier_init  = legacy_barrier_init;
global_variable EnterSynchronizationBarrier_t      win32_barrier_enter = legacy_barrier_enter;
global_variable DeleteSynchronizationBarrier_t     win32_barrier_delete = legacy_barrier_delete;

func void
win32_push_event(OS_Event event)
{
	if (g_win32_event_queue_count < OS_EVENT_QUEUE_CAP)
	{
		g_win32_event_queue[g_win32_event_queue_count] = event;
		g_win32_event_queue_count++;
	}
}

func LRESULT CALLBACK
win32_window_proc(HWND hwnd, UINT msg, WPARAM w_param, LPARAM l_param)
{
	switch (msg)
	{
	case WM_DESTROY:
	{
		g_win32_window_should_close = 1;
		OS_Event event = {0};
		event.kind = OS_Event_Kind_WindowClose;
		win32_push_event(event);
		PostQuitMessage(0);
		return 0;
	}
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		BeginPaint(hwnd, &ps);
		EndPaint(hwnd, &ps);
		OS_Event event = {0};
		event.kind = OS_Event_Kind_WindowRepaint;
		win32_push_event(event);
		return 0;
	}
	case WM_SIZE:
	{
		OS_Event event = {0};
		event.kind = OS_Event_Kind_WindowResize;
		event.width = LOWORD(l_param);
		event.height = HIWORD(l_param);
		win32_push_event(event);
		return 0;
	}
	case WM_SETFOCUS:
	{
		OS_Event event = {0};
		event.kind = OS_Event_Kind_WindowFocus;
		event.focused = 1;
		win32_push_event(event);
		return 0;
	}
	case WM_KILLFOCUS:
	{
		OS_Event event = {0};
		event.kind = OS_Event_Kind_WindowFocus;
		event.focused = 0;
		win32_push_event(event);
		return 0;
	}
	default:
		return DefWindowProcW(hwnd, msg, w_param, l_param);
	}
}

func void
win32_load_functions(void)
{
	HMODULE kernel32_module = GetModuleHandleA("kernel32.dll");
	InitializeSynchronizationBarrier_t init_fn = (InitializeSynchronizationBarrier_t)
		GetProcAddress(kernel32_module, "InitializeSynchronizationBarrier");
	if (init_fn)
	{
		g_win32_legacy_barrier = 0;
		win32_barrier_init = init_fn;
		win32_barrier_enter = (EnterSynchronizationBarrier_t)
			GetProcAddress(kernel32_module, "EnterSynchronizationBarrier");
		win32_barrier_delete = (DeleteSynchronizationBarrier_t)
			GetProcAddress(kernel32_module, "DeleteSynchronizationBarrier");
	}
}

func void
os_win32_initialize()
{
	win32_load_functions();
	InitializeCriticalSection(&g_win32_entity_mutex);

	g_win32_arena.reserved   = g_page_size * 8;
	g_win32_arena.committed  = g_page_size * 8;
	g_win32_arena.base_address = os_mem_reserve(0, g_page_size * 8);
	os_mem_commit(g_win32_arena.base_address, g_page_size * 8);
#ifdef DEBUG
	g_win32_arena.debug_owner_lane = (u32)-1;
#endif

	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);
	g_os_ticks_freq = (u64)freq.QuadPart;

	LARGE_INTEGER start;
	QueryPerformanceCounter(&start);
	g_os_ticks_start = (u64)start.QuadPart;
}

func LPSYNCHRONIZATION_BARRIER
win32_entity_barrier_ptr(Win32_Entity *entity)
{
	if (g_win32_legacy_barrier)
		return (LPSYNCHRONIZATION_BARRIER)&entity->legacy_barrier;
	return &entity->native_barrier;
}

func void*
os_mem_reserve(void *base_address, usize size)
{
    return VirtualAlloc(base_address, (SIZE_T)size, MEM_RESERVE, PAGE_READWRITE);
}

func b32
os_mem_commit(void *base_address, usize size)
{
    return VirtualAlloc(base_address, (SIZE_T)size, MEM_COMMIT, PAGE_READWRITE) != NULL;
}

func void
os_mem_release(void *address, usize size)
{
    (void)size;
    VirtualFree(address, 0, MEM_RELEASE);
}

func void
os_con_write(String8 text)
{
#ifdef DEBUG
	char buf[1024];
	usize len = text.size < 1023 ? text.size : 1023;
	mem_copy(buf, text.str, len);
	buf[len] = '\0';
	OutputDebugStringA(buf);
#else
	/* NOTE(yago.aispuro): Necesito en release una consola?
    DWORD bytes_written;
    WriteConsoleW(GetStdHandle(STD_OUTPUT_HANDLE),
              text_utf16.str, (DWORD)(text_utf16.size * 2),
              &bytes_written, 0);
	*/
#endif
}

struct Arg_Node
{
	char *argument;
	Arg_Node *next;
};

func void
os_parse_cmdline(Arena *arena, char ***argument_list_out, usize *argument_list_len_out)
{
    char *cursor		 = GetCommandLineA();
    usize argument_count = 0;
    b32 exe_skipped		 = 0;

	Arg_Node *first = 0;
	Arg_Node *last  = 0;

    while (*cursor)
    {
        while (*cursor == ' ' || *cursor == '\t') cursor++;
        if (!*cursor) break;

        char  *token_start;
        usize  token_char_count;

        if (*cursor == '"')
        {
            cursor++;
            token_start = cursor;
            while (*cursor && *cursor != '"') cursor++;
            token_char_count = (usize)(cursor - token_start);
            if (*cursor == '"') cursor++;
        }
        else
        {
            token_start = cursor;
            while (*cursor && *cursor != ' ' && *cursor != '\t') cursor++;
            token_char_count = (usize)(cursor - token_start);
        }

        if (!exe_skipped)
        {
            exe_skipped = 1;
        }
        else
        {
			Arg_Node *node = push_struct(arena, Arg_Node);

            node->argument = push_array(arena, char, token_char_count + 1);
            for (usize char_index = 0; char_index < token_char_count; char_index++)
            {
                node->argument[char_index] = token_start[char_index];
            }
            node->argument[token_char_count]          = '\0';
            argument_count++;

			queue_push(first, last, node);
        }
    }

	char **argument_list = argument_count > 0 ? push_array(arena, char *, argument_count) : 0;
	Arg_Node *ptr = first;
	for (usize argument_index = 0; argument_index < argument_count; argument_index++)
	{
		argument_list[argument_index] = ptr->argument;
		ptr = ptr->next;
	}

	*argument_list_out	   = argument_list;
	*argument_list_len_out = argument_count;
}

func void
os_sleep_ms(u32 ms)
{
	Sleep(ms);
}

func void
os_exit(u64 code)
{
	ExitProcess(code);
}

func OS_Barrier
os_barrier_alloc(u64 count)
{
	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *result = push_struct(&g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	win32_barrier_init(win32_entity_barrier_ptr(result), (LONG)count, -1);

	return (OS_Barrier){ (u64)(usize)result };
}

func void
os_barrier_wait(OS_Barrier barrier)
{
	assert(barrier.value != 0);

	Win32_Entity *win32_entity = (Win32_Entity *)(usize)barrier.value;
	if (win32_entity != 0)
	{
		win32_barrier_enter(win32_entity_barrier_ptr(win32_entity),
		                    SYNCHRONIZATION_BARRIER_FLAGS_BLOCK_ONLY);
	}
}

func OS_Mutex
os_mutex_alloc(void)
{
	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *entity = push_struct(&g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	InitializeCriticalSection(&entity->mutex);
	return (OS_Mutex){ (u64)(usize)entity };
}

func void
os_mutex_take(OS_Mutex mutex)
{
	assert(mutex.value != 0);
	EnterCriticalSection(&((Win32_Entity *)(usize)mutex.value)->mutex);
}

func void
os_mutex_drop(OS_Mutex mutex)
{
	assert(mutex.value != 0);
	LeaveCriticalSection(&((Win32_Entity *)(usize)mutex.value)->mutex);
}

func OS_CondVar
os_cond_var_alloc(void)
{
	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *entity = push_struct(&g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	InitializeConditionVariable(&entity->cond_var);
	return (OS_CondVar){ (u64)(usize)entity };
}

func b32
os_cond_var_wait(OS_CondVar cond_var, OS_Mutex mutex, u32 timeout_ms)
{
	assert(cond_var.value != 0 && mutex.value != 0);

	Win32_Entity *cond_var_entity = (Win32_Entity *)(usize)cond_var.value;
	Win32_Entity *mutex_entity    = (Win32_Entity *)(usize)mutex.value;
	return SleepConditionVariableCS(&cond_var_entity->cond_var,
	                                &mutex_entity->mutex, (DWORD)timeout_ms) != 0;
}

func void
os_cond_var_broadcast(OS_CondVar cond_var)
{
	assert(cond_var.value != 0);
	WakeAllConditionVariable(&((Win32_Entity *)(usize)cond_var.value)->cond_var);
}

func void
os_barrier_release(OS_Barrier barrier)
{
	assert(barrier.value != 0);

	Win32_Entity *win32_entity = (Win32_Entity *)(usize)barrier.value;
	if (win32_entity != 0)
	{
		win32_barrier_delete(win32_entity_barrier_ptr(win32_entity));
		/* TODO(cdecompilador): Release entity */
#ifdef DEBUG
		mem_clear((void *)win32_entity, sizeof(*win32_entity));
#endif
	}
}

func OS_File
os_file_open(const char *path)
{
	HANDLE hFile = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0,
	                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
	if (hFile == INVALID_HANDLE_VALUE) return (OS_File){ 0 };

	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *entity = push_struct(&g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	entity->hFile = hFile;
	return (OS_File){ (u64)(usize)entity };
}

func u64
os_file_size(OS_File file)
{
	assert(file.value != 0);
	Win32_Entity *entity = (Win32_Entity *)(usize)file.value;
	LARGE_INTEGER size;
	GetFileSizeEx(entity->hFile, &size);
	return (u64)size.QuadPart;
}

func void
os_file_read_at(OS_File file, u64 offset, u64 size, void *dest)
{
	assert(file.value != 0);
	Win32_Entity *entity = (Win32_Entity *)(usize)file.value;

	OVERLAPPED ov = {0};
	ov.Offset     = (DWORD)(offset & 0xFFFFFFFF);
	ov.OffsetHigh = (DWORD)(offset >> 32);

	DWORD bytes_read = 0;
	ReadFile(entity->hFile, dest, (DWORD)size, &bytes_read, &ov);
}

func void
os_file_close(OS_File file)
{
	assert(file.value != 0);
	Win32_Entity *entity = (Win32_Entity *)(usize)file.value;
	CloseHandle(entity->hFile);
#ifdef DEBUG
	entity->hFile = INVALID_HANDLE_VALUE;
#endif
}

func void
os_window_open(String8 title)
{
	assert(g_win32_window_entity == 0);

	Temp_Arena scratch = get_scratch();

	WNDCLASSW wc = {0};
	wc.style = CS_HREDRAW | CS_VREDRAW;
	wc.lpfnWndProc = win32_window_proc;
	wc.hInstance = GetModuleHandleW(0);
	wc.hCursor = LoadCursorW(0, MAKEINTRESOURCEW(32512));
	wc.lpszClassName = L"VulkanDrawingApp";

	RegisterClassW(&wc);

	String16 wide_title = string8_to_string16(scratch.arena, title);

	HWND hwnd = CreateWindowExW(
		0,
		L"VulkanDrawingApp",
		(LPCWSTR)wide_title.str,
		WS_OVERLAPPEDWINDOW,
		CW_USEDEFAULT, CW_USEDEFAULT,
		800, 600,
		0, 0,
		GetModuleHandleW(0),
		0
	);
	assert(hwnd != 0);

	release_scratch(scratch);

	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *entity = push_struct(&g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);
	entity->hwnd = hwnd;
	g_win32_window_entity = entity;

	ShowWindow(hwnd, SW_SHOW);
	UpdateWindow(hwnd);
}

func void
os_window_set_title(String8 title)
{
	Temp_Arena scratch = get_scratch();
	String16 wide_title = string8_to_string16(scratch.arena, title);
	SetWindowTextW(g_win32_window_entity->hwnd, (LPCWSTR)wide_title.str);
	release_scratch(scratch);
}

func void
os_window_poll_events(Arena *arena, OS_Event **events_out, u32 *event_count_out)
{
	MSG msg;
	while (PeekMessageW(&msg, g_win32_window_entity->hwnd, 0, 0, PM_REMOVE))
	{
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}

	u32 count = g_win32_event_queue_count;
	OS_Event *events = 0;
	if (count > 0)
	{
		events = push_array(arena, OS_Event, count);
		for (u32 i = 0; i < count; i++)
			events[i] = g_win32_event_queue[i];
		g_win32_event_queue_count = 0;
	}

	*events_out = events;
	*event_count_out = count;
}

func b32
os_window_should_close(void)
{
	return g_win32_window_should_close;
}

func Win32_Entity *
os_window_get_handle(void)
{
	return g_win32_window_entity;
}

func u64
os_get_ticks(void)
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return (u64)now.QuadPart;
}

#endif
