#include "os.h"

global_variable u64 g_os_ticks_freq;
global_variable u64 g_os_ticks_start;

root_function u64
os_get_ns(void)
{
	u64 elapsed = os_get_ticks() - g_os_ticks_start;
	return elapsed * 1000000000ULL / g_os_ticks_freq;
}

root_function f64
os_get_ms(void)
{
	u64 elapsed = os_get_ticks() - g_os_ticks_start;
	return (f64)elapsed * 1000.0 / (f64)g_os_ticks_freq;
}

root_function f64
os_get_s(void)
{
	u64 elapsed = os_get_ticks() - g_os_ticks_start;
	return (f64)elapsed / (f64)g_os_ticks_freq;
}

internal_function void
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
		break_debugger();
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

root_function void os_con_write_u8(u8 number) { _os_con_write_number(&number, 8); }
root_function void os_con_write_u16(u16 number) { _os_con_write_number(&number, 16); }
root_function void os_con_write_u32(u32 number) { _os_con_write_number(&number, 32); }
root_function void os_con_write_u64(u64 number) { _os_con_write_number(&number, 64); }

#ifdef VKDA_WIN

/* TODO(cdecompilador): Implement a free list for g_win32_arena or implement the EntityPool
 * abstraction to enforce an arena of just 1 same size struct */
global_variable Arena *g_win32_arena;
global_variable CRITICAL_SECTION g_win32_entity_mutex;

global_variable Win32_Entity *g_win32_window_entity;
global_variable b32 g_win32_window_should_close;

#define OS_EVENT_QUEUE_CAP 256
global_variable OS_Event g_win32_event_queue[OS_EVENT_QUEUE_CAP];
global_variable u32 g_win32_event_queue_count;

global_variable OS_Key  g_win32_key_table[256];
global_variable u32     g_win32_pending_high_surrogate;
global_variable Vec2F32 g_win32_mouse_position;
global_variable u32     g_win32_mouse_button_mask;
global_variable b32     g_win32_mouse_tracking;
global_variable b32     g_win32_mouse_in_window;

internal_function void
win32_key_table_init(void)
{
	for (u32 i = 0; i < 26; i++) g_win32_key_table['A' + i]        = (OS_Key)(OS_Key_A + i);
	for (u32 i = 0; i < 10; i++) g_win32_key_table['0' + i]        = (OS_Key)(OS_Key_0 + i);
	for (u32 i = 0; i < 12; i++) g_win32_key_table[VK_F1 + i]      = (OS_Key)(OS_Key_F1 + i);
	for (u32 i = 0; i < 10; i++) g_win32_key_table[VK_NUMPAD0 + i] = (OS_Key)(OS_Key_Numpad0 + i);

	g_win32_key_table[VK_SPACE]     = OS_Key_Space;
	g_win32_key_table[VK_RETURN]    = OS_Key_Enter;
	g_win32_key_table[VK_TAB]       = OS_Key_Tab;
	g_win32_key_table[VK_BACK]      = OS_Key_Backspace;
	g_win32_key_table[VK_ESCAPE]    = OS_Key_Escape;
	g_win32_key_table[VK_INSERT]    = OS_Key_Insert;
	g_win32_key_table[VK_DELETE]    = OS_Key_Delete;
	g_win32_key_table[VK_HOME]      = OS_Key_Home;
	g_win32_key_table[VK_END]       = OS_Key_End;
	g_win32_key_table[VK_PRIOR]     = OS_Key_PageUp;
	g_win32_key_table[VK_NEXT]      = OS_Key_PageDown;
	g_win32_key_table[VK_LEFT]      = OS_Key_Left;
	g_win32_key_table[VK_RIGHT]     = OS_Key_Right;
	g_win32_key_table[VK_UP]        = OS_Key_Up;
	g_win32_key_table[VK_DOWN]      = OS_Key_Down;

	g_win32_key_table[VK_OEM_MINUS]  = OS_Key_Minus;
	g_win32_key_table[VK_OEM_PLUS]   = OS_Key_Equal;
	g_win32_key_table[VK_OEM_4]      = OS_Key_LeftBracket;
	g_win32_key_table[VK_OEM_6]      = OS_Key_RightBracket;
	g_win32_key_table[VK_OEM_5]      = OS_Key_Backslash;
	g_win32_key_table[VK_OEM_1]      = OS_Key_Semicolon;
	g_win32_key_table[VK_OEM_7]      = OS_Key_Apostrophe;
	g_win32_key_table[VK_OEM_COMMA]  = OS_Key_Comma;
	g_win32_key_table[VK_OEM_PERIOD] = OS_Key_Period;
	g_win32_key_table[VK_OEM_2]      = OS_Key_Slash;
	g_win32_key_table[VK_OEM_3]      = OS_Key_Grave;

	g_win32_key_table[VK_LSHIFT]   = OS_Key_LeftShift;
	g_win32_key_table[VK_RSHIFT]   = OS_Key_RightShift;
	g_win32_key_table[VK_LCONTROL] = OS_Key_LeftCtrl;
	g_win32_key_table[VK_RCONTROL] = OS_Key_RightCtrl;
	g_win32_key_table[VK_LMENU]    = OS_Key_LeftAlt;
	g_win32_key_table[VK_RMENU]    = OS_Key_RightAlt;
	g_win32_key_table[VK_LWIN]     = OS_Key_LeftSuper;
	g_win32_key_table[VK_RWIN]     = OS_Key_RightSuper;
	g_win32_key_table[VK_APPS]     = OS_Key_Menu;

	/* NOTE(yago.aispuro): MapVirtualKey con MAPVK_VSC_TO_VK_EX no siempre resuelve el lado, asi
	 * que las variantes sin lado caen a la izquierda en vez de quedarse en OS_Key_None */
	g_win32_key_table[VK_SHIFT]   = OS_Key_LeftShift;
	g_win32_key_table[VK_CONTROL] = OS_Key_LeftCtrl;
	g_win32_key_table[VK_MENU]    = OS_Key_LeftAlt;

	g_win32_key_table[VK_CAPITAL]  = OS_Key_CapsLock;
	g_win32_key_table[VK_NUMLOCK]  = OS_Key_NumLock;
	g_win32_key_table[VK_SCROLL]   = OS_Key_ScrollLock;
	g_win32_key_table[VK_SNAPSHOT] = OS_Key_PrintScreen;
	g_win32_key_table[VK_PAUSE]    = OS_Key_Pause;

	g_win32_key_table[VK_DECIMAL]  = OS_Key_NumpadDecimal;
	g_win32_key_table[VK_DIVIDE]   = OS_Key_NumpadDivide;
	g_win32_key_table[VK_MULTIPLY] = OS_Key_NumpadMultiply;
	g_win32_key_table[VK_SUBTRACT] = OS_Key_NumpadSubtract;
	g_win32_key_table[VK_ADD]      = OS_Key_NumpadAdd;
}

internal_function u32
win32_modifiers_now(void)
{
	/* NOTE(yago.aispuro): GetKeyState y no GetAsyncKeyState: esta sincronizado con la cola de
	 * mensajes y devuelve el estado en el momento en que se genero el mensaje que se procesa */
	u32 result = 0;
	if (GetKeyState(VK_SHIFT)   & 0x8000) result |= OS_Modifier_Shift;
	if (GetKeyState(VK_CONTROL) & 0x8000) result |= OS_Modifier_Ctrl;
	if (GetKeyState(VK_MENU)    & 0x8000) result |= OS_Modifier_Alt;
	if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) result |= OS_Modifier_Super;
	return result;
}

internal_function u32
win32_modifiers_from_mk(u32 mk_flags)
{
	/* NOTE(yago.aispuro): los flags MK_ no traen Alt, hay que preguntarlo aparte */
	u32 result = 0;
	if (mk_flags & MK_SHIFT)   result |= OS_Modifier_Shift;
	if (mk_flags & MK_CONTROL) result |= OS_Modifier_Ctrl;
	if (GetKeyState(VK_MENU) & 0x8000) result |= OS_Modifier_Alt;
	if ((GetKeyState(VK_LWIN) | GetKeyState(VK_RWIN)) & 0x8000) result |= OS_Modifier_Super;
	return result;
}

internal_function BOOL WINAPI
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

internal_function BOOL WINAPI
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

internal_function BOOL WINAPI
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

internal_function void
win32_push_event(OS_Event event)
{
	if (g_win32_event_queue_count < OS_EVENT_QUEUE_CAP)
	{
		g_win32_event_queue[g_win32_event_queue_count] = event;
		g_win32_event_queue_count++;
	}
}

internal_function void
win32_release_all_mouse_buttons(void)
{
	for (u32 button = 0; button < OS_MouseButton_COUNT; button++)
	{
		if ((g_win32_mouse_button_mask & (1u << button)) == 0) continue;
		OS_Event event = {0};
		event.kind           = OS_Event_Kind_MouseRelease;
		event.mouse_button   = (OS_MouseButton)button;
		event.mouse_position = g_win32_mouse_position;
		win32_push_event(event);
	}
	g_win32_mouse_button_mask = 0;
}

internal_function LRESULT CALLBACK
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
		/* NOTE(yago.aispuro): lo que estuviera pulsado al perder el foco no genera su UP */
		win32_release_all_mouse_buttons();
		g_win32_pending_high_surrogate = 0;

		OS_Event event = {0};
		event.kind = OS_Event_Kind_WindowFocus;
		event.focused = 0;
		win32_push_event(event);
		return 0;
	}
	case WM_KEYDOWN:
	case WM_SYSKEYDOWN:
	case WM_KEYUP:
	case WM_SYSKEYUP:
	{
		WORD vk_code   = LOWORD(w_param);
		WORD key_flags = HIWORD(l_param);
		WORD scan_code = LOBYTE(key_flags);
		if (key_flags & KF_EXTENDED) scan_code = MAKEWORD(scan_code, 0xE0);

		/* NOTE(yago.aispuro): la Shift derecha NO lleva el flag de tecla extendida, se distingue
		 * solo por scan code (0x2A vs 0x36). Reconstruir antes el prefijo 0xE0 es obligatorio o
		 * Ctrl y Alt derechos colapsan tambien a los izquierdos */
		if (vk_code == VK_SHIFT || vk_code == VK_CONTROL || vk_code == VK_MENU)
		{
			WORD mapped = LOWORD(MapVirtualKeyW(scan_code, MAPVK_VSC_TO_VK_EX));
			if (mapped != 0) vk_code = mapped;
		}

		OS_Key key = g_win32_key_table[vk_code & 0xFF];
		if (vk_code == VK_RETURN && (key_flags & KF_EXTENDED)) key = OS_Key_NumpadEnter;

		b32 is_up = (key_flags & KF_UP) != 0;

		OS_Event event = {0};
		event.kind         = is_up ? OS_Event_Kind_KeyRelease : OS_Event_Kind_KeyPress;
		event.key          = key;
		event.modifiers    = win32_modifiers_now();
		event.repeat_count = is_up ? 1 : LOWORD(l_param);
		event.is_repeat    = !is_up && (key_flags & KF_REPEAT) != 0;
		win32_push_event(event);

		/* NOTE(yago.aispuro): si no se reenvian los SYS a DefWindowProc se deshabilitan todas las
		 * operaciones de sistema con Alt: Alt+Tab, Alt+Esc, menus y menu de sistema */
		if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP)
			return DefWindowProcW(hwnd, msg, w_param, l_param);
		return 0;
	}
	case WM_CHAR:
	{
		u32 unit = (u32)w_param;

		/* NOTE(yago.aispuro): WM_CHAR trae unidades UTF-16, los caracteres fuera del BMP llegan
		 * como dos mensajes separados */
		if (unit >= 0xD800 && unit <= 0xDBFF)
		{
			g_win32_pending_high_surrogate = unit;
			return 0;
		}

		u32 codepoint = unit;
		if (unit >= 0xDC00 && unit <= 0xDFFF)
		{
			if (g_win32_pending_high_surrogate == 0) return 0;
			codepoint = 0x10000
			          + ((g_win32_pending_high_surrogate - 0xD800) << 10)
			          + (unit - 0xDC00);
		}
		g_win32_pending_high_surrogate = 0;

		/* NOTE(yago.aispuro): Backspace, Tab, Enter y Escape llegan tambien por WM_CHAR; se
		 * tratan como teclas, meterlos en el flujo de texto insertaria basura en un campo */
		if (codepoint < 0x20 || codepoint == 0x7F) return 0;

		OS_Event event = {0};
		event.kind      = OS_Event_Kind_Text;
		event.codepoint = codepoint;
		event.modifiers = win32_modifiers_now();
		win32_push_event(event);
		return 0;
	}
	case WM_MOUSEMOVE:
	{
		Vec2F32 position = v2f((f32)GET_X_LPARAM(l_param), (f32)GET_Y_LPARAM(l_param));

		/* NOTE(yago.aispuro): el tracking es de un solo disparo, se cancela en cada
		 * WM_MOUSELEAVE y hay que re-armarlo */
		if (!g_win32_mouse_tracking)
		{
			TRACKMOUSEEVENT track = {0};
			track.cbSize    = sizeof(track);
			track.dwFlags   = TME_LEAVE;
			track.hwndTrack = hwnd;
			TrackMouseEvent(&track);
			g_win32_mouse_tracking  = 1;
			g_win32_mouse_in_window = 1;
		}

		OS_Event event = {0};
		event.kind           = OS_Event_Kind_MouseMove;
		event.mouse_position = position;
		event.mouse_delta    = v2f(position.x - g_win32_mouse_position.x,
		                           position.y - g_win32_mouse_position.y);
		event.modifiers      = win32_modifiers_from_mk((u32)w_param);
		g_win32_mouse_position = position;
		win32_push_event(event);
		return 0;
	}
	case WM_MOUSELEAVE:
	{
		g_win32_mouse_tracking  = 0;
		g_win32_mouse_in_window = 0;

		OS_Event event = {0};
		event.kind = OS_Event_Kind_MouseLeave;
		win32_push_event(event);
		return 0;
	}
	case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP:
	case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_RBUTTONUP:
	case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_MBUTTONUP:
	case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: case WM_XBUTTONUP:
	{
		b32 is_x_button = (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK ||
		                   msg == WM_XBUTTONUP);
		/* NOTE(yago.aispuro): el doble clic NO genera un segundo DOWN, la secuencia es
		 * DOWN, UP, DBLCLK, UP. Si el DBLCLK no cuenta como pulsacion la mascara se desincroniza */
		b32 is_down = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK ||
		               msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK ||
		               msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK ||
		               msg == WM_XBUTTONDOWN || msg == WM_XBUTTONDBLCLK);
		b32 is_double = (msg == WM_LBUTTONDBLCLK || msg == WM_RBUTTONDBLCLK ||
		                 msg == WM_MBUTTONDBLCLK || msg == WM_XBUTTONDBLCLK);

		OS_MouseButton button = OS_MouseButton_Left;
		if (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK || msg == WM_RBUTTONUP)
			button = OS_MouseButton_Right;
		else if (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONDBLCLK || msg == WM_MBUTTONUP)
			button = OS_MouseButton_Middle;
		else if (is_x_button)
			button = GET_XBUTTON_WPARAM(w_param) == XBUTTON2 ? OS_MouseButton_X2
			                                                 : OS_MouseButton_X1;

		Vec2F32 position = v2f((f32)GET_X_LPARAM(l_param), (f32)GET_Y_LPARAM(l_param));
		g_win32_mouse_position = position;

		if (is_down)
		{
			if (g_win32_mouse_button_mask == 0) SetCapture(hwnd);
			g_win32_mouse_button_mask |= (1u << button);
		}
		else
		{
			g_win32_mouse_button_mask &= ~(1u << button);
			if (g_win32_mouse_button_mask == 0 && GetCapture() == hwnd) ReleaseCapture();
		}

		OS_Event event = {0};
		event.kind            = is_down ? OS_Event_Kind_MousePress : OS_Event_Kind_MouseRelease;
		event.mouse_button    = button;
		event.mouse_position  = position;
		event.is_double_click = is_double;
		event.modifiers       = win32_modifiers_from_mk(is_x_button
		                                                ? GET_KEYSTATE_WPARAM(w_param)
		                                                : (u32)w_param);
		win32_push_event(event);

		/* NOTE(yago.aispuro): los X button son los unicos que deben devolver TRUE, no 0 */
		if (is_x_button) return TRUE;
		return 0;
	}
	case WM_CAPTURECHANGED:
	{
		/* NOTE(yago.aispuro): el capture es robable (otro hilo, loop modal, Alt+Tab) y en esos
		 * casos el UP no llega nunca, asi que un arrastre montado solo sobre DOWN/UP se queda
		 * colgado. Se sintetizan los releases que falten. La doc prohibe llamar a SetCapture
		 * desde aqui */
		win32_release_all_mouse_buttons();
		return 0;
	}
	case WM_MOUSEWHEEL:
	case WM_MOUSEHWHEEL:
	{
		/* NOTE(yago.aispuro): la rueda es la unica que da coordenadas de PANTALLA, el resto de
		 * mensajes de raton las dan de cliente */
		POINT point;
		point.x = GET_X_LPARAM(l_param);
		point.y = GET_Y_LPARAM(l_param);
		ScreenToClient(hwnd, &point);

		/* NOTE(yago.aispuro): zDelta no siempre es +-120, las ruedas de alta resolucion y los
		 * touchpads de precision mandan fracciones */
		f32 delta = (f32)GET_WHEEL_DELTA_WPARAM(w_param) / (f32)WHEEL_DELTA;

		OS_Event event = {0};
		event.kind           = OS_Event_Kind_MouseScroll;
		event.mouse_position = v2f((f32)point.x, (f32)point.y);
		event.scroll         = msg == WM_MOUSEWHEEL ? v2f(0.f, delta) : v2f(delta, 0.f);
		event.modifiers      = win32_modifiers_from_mk(GET_KEYSTATE_WPARAM(w_param));
		win32_push_event(event);
		return 0;
	}
	default:
		return DefWindowProcW(hwnd, msg, w_param, l_param);
	}
}

internal_function void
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

root_function void
os_win32_initialize(void)
{
	win32_load_functions();
	InitializeCriticalSection(&g_win32_entity_mutex);

	g_win32_arena = arena_alloc(.reserve_size = mb(1),
	                            .commit_size  = g_page_size * 8,
	                            .name         = S("win32"));

	LARGE_INTEGER freq;
	QueryPerformanceFrequency(&freq);
	g_os_ticks_freq = (u64)freq.QuadPart;

	LARGE_INTEGER start;
	QueryPerformanceCounter(&start);
	g_os_ticks_start = (u64)start.QuadPart;
}

internal_function LPSYNCHRONIZATION_BARRIER
win32_entity_barrier_ptr(Win32_Entity *entity)
{
	if (g_win32_legacy_barrier)
		return (LPSYNCHRONIZATION_BARRIER)&entity->legacy_barrier;
	return &entity->native_barrier;
}

root_function void*
os_mem_reserve(void *base_address, usize size)
{
    return VirtualAlloc(base_address, (SIZE_T)size, MEM_RESERVE, PAGE_READWRITE);
}

root_function b32
os_mem_commit(void *base_address, usize size)
{
    return VirtualAlloc(base_address, (SIZE_T)size, MEM_COMMIT, PAGE_READWRITE) != NULL;
}

root_function void
os_mem_release(void *address, usize size)
{
    (void)size;
    VirtualFree(address, 0, MEM_RELEASE);
}

root_function void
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

root_function void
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

root_function void
os_sleep_ms(u32 ms)
{
	Sleep(ms);
}

root_function void
os_exit(u64 code)
{
	ExitProcess(code);
}

root_function OS_Barrier
os_barrier_alloc(u64 count)
{
	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *result = push_struct(g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	win32_barrier_init(win32_entity_barrier_ptr(result), (LONG)count, -1);

	return (OS_Barrier){ (u64)(usize)result };
}

root_function void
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

root_function OS_Mutex
os_mutex_alloc(void)
{
	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *entity = push_struct(g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	InitializeCriticalSection(&entity->mutex);
	return (OS_Mutex){ (u64)(usize)entity };
}

root_function void
os_mutex_take(OS_Mutex mutex)
{
	assert(mutex.value != 0);
	EnterCriticalSection(&((Win32_Entity *)(usize)mutex.value)->mutex);
}

root_function void
os_mutex_drop(OS_Mutex mutex)
{
	assert(mutex.value != 0);
	LeaveCriticalSection(&((Win32_Entity *)(usize)mutex.value)->mutex);
}

root_function OS_CondVar
os_cond_var_alloc(void)
{
	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *entity = push_struct(g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	InitializeConditionVariable(&entity->cond_var);
	return (OS_CondVar){ (u64)(usize)entity };
}

root_function b32
os_cond_var_wait(OS_CondVar cond_var, OS_Mutex mutex, u32 timeout_ms)
{
	assert(cond_var.value != 0 && mutex.value != 0);

	Win32_Entity *cond_var_entity = (Win32_Entity *)(usize)cond_var.value;
	Win32_Entity *mutex_entity    = (Win32_Entity *)(usize)mutex.value;
	return SleepConditionVariableCS(&cond_var_entity->cond_var,
	                                &mutex_entity->mutex, (DWORD)timeout_ms) != 0;
}

root_function void
os_cond_var_broadcast(OS_CondVar cond_var)
{
	assert(cond_var.value != 0);
	WakeAllConditionVariable(&((Win32_Entity *)(usize)cond_var.value)->cond_var);
}

root_function void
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

root_function OS_File
os_file_open(const char *path)
{
	HANDLE hFile = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, 0,
	                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
	if (hFile == INVALID_HANDLE_VALUE) return (OS_File){ 0 };

	EnterCriticalSection(&g_win32_entity_mutex);
		Win32_Entity *entity = push_struct(g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);

	entity->hFile = hFile;
	return (OS_File){ (u64)(usize)entity };
}

root_function u64
os_file_size(OS_File file)
{
	assert(file.value != 0);
	Win32_Entity *entity = (Win32_Entity *)(usize)file.value;
	LARGE_INTEGER size;
	GetFileSizeEx(entity->hFile, &size);
	return (u64)size.QuadPart;
}

root_function void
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

root_function void
os_file_close(OS_File file)
{
	assert(file.value != 0);
	Win32_Entity *entity = (Win32_Entity *)(usize)file.value;
	CloseHandle(entity->hFile);
#ifdef DEBUG
	entity->hFile = INVALID_HANDLE_VALUE;
#endif
}

root_function void
os_window_open(String8 title)
{
	assert(g_win32_window_entity == 0);

	Temp_Arena scratch = get_scratch();

	win32_key_table_init();

	WNDCLASSW wc = {0};
	/* NOTE(yago.aispuro): sin CS_DBLCLKS no llega ningun WM_?BUTTONDBLCLK, y no se puede anadir
	 * despues de RegisterClass */
	wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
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
		Win32_Entity *entity = push_struct(g_win32_arena, Win32_Entity);
	LeaveCriticalSection(&g_win32_entity_mutex);
	entity->hwnd = hwnd;
	g_win32_window_entity = entity;

	ShowWindow(hwnd, SW_SHOW);
	UpdateWindow(hwnd);
}

root_function void
os_window_set_title(String8 title)
{
	Temp_Arena scratch = get_scratch();
	String16 wide_title = string8_to_string16(scratch.arena, title);
	SetWindowTextW(g_win32_window_entity->hwnd, (LPCWSTR)wide_title.str);
	release_scratch(scratch);
}

root_function void
os_window_poll_events(Arena *arena, OS_Event **events_out, u32 *event_count_out)
{
	/* NOTE(yago.aispuro): sin filtro de ventana, si no los mensajes posteados al hilo
	 * (hwnd == NULL), entre ellos el WM_QUIT de PostQuitMessage, no se recuperan nunca */
	MSG msg;
	while (PeekMessageW(&msg, 0, 0, 0, PM_REMOVE))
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

root_function b32
os_window_should_close(void)
{
	return g_win32_window_should_close;
}

root_function OS_Input_State
os_input_state(void)
{
	OS_Input_State result;
	result.mouse_position    = g_win32_mouse_position;
	result.mouse_button_mask = g_win32_mouse_button_mask;
	result.modifiers         = win32_modifiers_now();
	result.mouse_in_window   = g_win32_mouse_in_window;
	return result;
}

root_function Win32_Entity *
os_window_get_handle(void)
{
	return g_win32_window_entity;
}

root_function u64
os_get_ticks(void)
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return (u64)now.QuadPart;
}

#endif
