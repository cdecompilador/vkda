struct Worker_Args
{
	u32 lane_index;
	char **argv;
	usize argc;
};

func DWORD WINAPI
win32_worker_thread(LPVOID lp_param)
{
	Worker_Args *args = (Worker_Args *)lp_param;
	tc_initialize(args->lane_index);

	startup(args->argv, args->argc);
	return 0;
}

__declspec(dllimport) UINT __stdcall timeBeginPeriod(UINT uPeriod);

int
main(void)
{
	timeBeginPeriod(1);

	SYSTEM_INFO sysinfo;
	GetSystemInfo(&sysinfo);
	DWORD cpu_count = sysinfo.dwNumberOfProcessors;

	os_win32_initialize();

	char **argv;
	usize argc;
	os_parse_cmdline(&g_win32_arena, &argv, &argc);

	g_broadcast_memory = os_mem_reserve(0, max_broadcast_size);
	os_mem_commit(g_broadcast_memory, max_broadcast_size);
	mem_zero(g_broadcast_memory, max_broadcast_size);

	g_lane_count = (u32)cpu_count;
	g_barrier = os_barrier_alloc(cpu_count);

	Worker_Args *worker_args = push_array(&g_win32_arena, Worker_Args, cpu_count);
	HANDLE *threads = push_array(&g_win32_arena, HANDLE, cpu_count);
	for (DWORD i = 1; i < cpu_count; i++)
	{
		worker_args[i].lane_index = (u32)i;
		worker_args[i].argv = argv;
		worker_args[i].argc = argc;
		threads[i] = CreateThread(0, 0, win32_worker_thread, &worker_args[i], 0, 0);
	}

	worker_args[0].lane_index = 0;
	worker_args[0].argv = argv;
	worker_args[0].argc = argc;
	win32_worker_thread(&worker_args[0]);

	WaitForMultipleObjects(cpu_count, threads, TRUE, INFINITE);

	return 0;
}
