#pragma once

/*
 * math types
 */

struct Vec2F32
{
	float x;
	float y;
};
typedef struct Vec2F32 Vec2F32;

struct Vec4F32
{
	float x;
	float y;
	float z;
	float w;
};
typedef struct Vec4F32 Vec4F32;

struct Rng2F32
{
	Vec2F32 min;
	Vec2F32 max;
};
typedef struct Rng2F32 Rng2F32;

struct Vec2S32 { i32 x; i32 y; };
typedef struct Vec2S32 Vec2S32;

struct Rng2S32 { Vec2S32 min; Vec2S32 max; };
typedef struct Rng2S32 Rng2S32;

struct RectU16 { u16 x, y, w, h; };
typedef struct RectU16 RectU16;

struct RectU32 { u32 x, y, w, h; };
typedef struct RectU32 RectU32;

struct Mat3x3F32
{
	float v[3][3];
};
typedef struct Mat3x3F32 Mat3x3F32;

struct Mat4x4F32
{
	float v[4][4];
};
typedef struct Mat4x4F32 Mat4x4F32;

root_function Vec2F32 v2f(float x, float y);
root_function Vec4F32 v4f(float x, float y, float z, float w);
root_function Vec4F32 v4f_0(void);
root_function Rng2F32 rng2f(Vec2F32 mn, Vec2F32 mx);
root_function Vec2S32 v2s32(i32 x, i32 y);
root_function Rng2S32 rng2s32(Vec2S32 mn, Vec2S32 mx);

root_function Mat3x3F32 mat3x3f_identity(void);
root_function Mat3x3F32 mat3x3f_translate(Vec2F32 offset);
root_function Mat3x3F32 mat3x3f_scale(Vec2F32 scale);
root_function Mat3x3F32 mat3x3f_mul(Mat3x3F32 a, Mat3x3F32 b);
root_function Mat4x4F32 mat4x4f_identity(void);
root_function Mat4x4F32 mat4x4f_mul(Mat4x4F32 a, Mat4x4F32 b);
root_function Vec4F32   mat4x4f_mul_v4f(Mat4x4F32 m, Vec4F32 v);

root_function u32     cubic_roots_01(float a, float b, float c, float d, float roots[3]);
root_function Rng2F32 bezier3_bounds(Vec2F32 p0, Vec2F32 p1, Vec2F32 p2, Vec2F32 p3);
