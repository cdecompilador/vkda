#pragma once

/*
 * Strings
 */

root_function String8  S(char *c_str);
root_function void     string8_codepoint(u8 *chr, u32 *codepoint_out, u32 *byte_count_out);
root_function String16 string8_to_string16(Arena *arena, String8 src);
root_function char    *string8_to_cstring(Arena *arena, String8 src);

root_function String8 vpush_stringf(Arena *arena, char *fmt, _va_list ap);
root_function String8 _push_stringf(Arena *arena, char *fmt, ...);
#define push_stringf(arena, fmt, ...) _push_stringf(arena, fmt, ##__VA_ARGS__)

struct StringBuilder8
{
	Temp_Arena saved_arena;
};
typedef struct StringBuilder8 StringBuilder8;

root_function StringBuilder8 sb_init(Arena *arena);
root_function void           sb_pushf(StringBuilder8 *sb, char *fmt, ...);
root_function String8        sb_build(StringBuilder8 *sb);
