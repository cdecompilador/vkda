#include "render.h"

root_function R_Handle
r_handle_zero(void)
{
	R_Handle r = {0};
	return r;
}

root_function b32
r_handle_match(R_Handle a, R_Handle b)
{
	return a.v == b.v;
}

root_function R_BatchList
r_batch_list_make(usize inst_size)
{
	R_BatchList r = {0};
	r.bytes_per_inst = inst_size;
	return r;
}

root_function void *
r_batch_list_push_inst(Arena *arena, R_BatchList *list, usize batch_inst_cap)
{
	R_BatchNode *node = list->last;
	usize inst_size = list->bytes_per_inst;

	if (node == 0 || node->val.byte_count + inst_size > node->val.byte_cap)
	{
		node = push_struct(arena, R_BatchNode);
		node->val.byte_cap = batch_inst_cap * inst_size;
		node->val.v = push_array(arena, u8, node->val.byte_cap);
		node->val.byte_count = 0;
		queue_push(list->first, list->last, node);
		list->batch_count++;
	}

	void *result = node->val.v + node->val.byte_count;
	node->val.byte_count += inst_size;
	list->total_inst_count++;
	mem_zero(result, inst_size);
	return result;
}

root_function R_Pass *
r_pass_list_push(Arena *arena, R_PassList *list, enum R_PassKind kind)
{
	R_PassNode *node = push_struct(arena, R_PassNode);
	node->val.kind = kind;

	switch (kind)
	{
	case R_PassKind_UI:
		node->val.params_ui = push_struct(arena, R_PassParams_UI);
		break;
	case R_PassKind_Gizmo:
		node->val.params_gizmo = push_struct(arena, R_PassParams_Gizmo);
		break;
	case R_PassKind_Blur:
		node->val.params_blur = push_struct(arena, R_PassParams_Blur);
		break;
	default:
		break;
	}

	queue_push(list->first, list->last, node);
	list->count++;
	return &node->val;
}

global_variable float r_dt;
global_variable float r_target_dt;
global_variable u64 r_frame_start_ticks;
global_variable R_Frame r_frame_pool[R_FRAME_COUNT];
global_variable u32 r_frame_write_idx;
global_variable R_Frame *r_active_frame;

root_function void
r_window_submit(R_Handle window, R_PassList *passes)
{
	(void)window;
	assert(r_active_frame != 0);
	r_active_frame->passes = passes;
}

root_function Arena *
r_frame_arena(void)
{
	return r_active_frame->arena;
}

root_function void
r_begin_frame(void)
{
	if (r_frame_start_ticks != 0)
	{
		u64 pre_sleep_ticks = os_get_ticks();

		if (r_target_dt > 0.f)
		{
			float remaining_s;
			do {
				u64 elapsed = os_get_ticks() - r_frame_start_ticks;
				remaining_s = r_target_dt - (float)elapsed / (float)g_os_ticks_freq;
				if (remaining_s > 0.002f)
					os_sleep_ms(1);
			} while (remaining_s > 0.f);
		}

		u64 post_sleep_ticks = os_get_ticks();
		u64 total_elapsed = post_sleep_ticks - r_frame_start_ticks;
		r_dt = (float)total_elapsed / (float)g_os_ticks_freq;
	}
	r_frame_start_ticks = os_get_ticks();

	u32 slot = r_frame_write_idx % R_FRAME_COUNT;
	r_active_frame = &r_frame_pool[slot];
	arena_clear(r_active_frame->arena);
	r_active_frame->passes = 0;
}

root_function R_Frame *
r_end_frame(void)
{
	R_Frame *frame = r_active_frame;
	r_frame_write_idx++;
	return frame;
}


