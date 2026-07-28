struct Worker_Args
{
	u32 lane_index;
};

func DWORD WINAPI
win32_worker_thread(LPVOID lp_param)
{
	Worker_Args *args = (Worker_Args *)lp_param;
	tc_initialize(args->lane_index);

	detached_entry();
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
	if (cpu_count > 63) cpu_count = 63;
	g_lane_count = (u32)cpu_count;

	os_win32_initialize();

	/* NOTE(yago.aispuro): el hilo principal no es un lane, pero necesita contexto de hilo
	 * (scratch arenas y slot de dibujo propio); se le da el índice justo detrás de los lanes */
	tc_initialize(g_lane_count);

	char **argv;
	usize argc;
	os_parse_cmdline(&g_win32_arena, &argv, &argc);

	g_broadcast_memory = os_mem_reserve(0, max_broadcast_size);
	os_mem_commit(g_broadcast_memory, max_broadcast_size);
	mem_zero(g_broadcast_memory, max_broadcast_size);

	g_barrier = os_barrier_alloc(cpu_count);
	dr_rings_init();

	Worker_Args *worker_args = push_array(&g_win32_arena, Worker_Args, cpu_count);
	HANDLE *threads = push_array(&g_win32_arena, HANDLE, cpu_count);
	for (DWORD i = 0; i < cpu_count; i++)
	{
		worker_args[i].lane_index = (u32)i;
		threads[i] = CreateThread(0, 0, win32_worker_thread, &worker_args[i], 0, 0);
	}

	main_entry(argv, argc);

	WaitForMultipleObjects(cpu_count, threads, TRUE, INFINITE);

	return 0;
}
