#pragma once

#include "../draw/draw.h"

root_function String8 app_build_title(Arena *arena, float dt);
root_function void    main_entry(char **argv, usize argc);
root_function void    detached_entry(void);

#ifdef VKDA_WIN

struct Worker_Args
{
	u32 lane_index;
};
typedef struct Worker_Args Worker_Args;

#endif
