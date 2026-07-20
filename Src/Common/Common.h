#pragma once

#include <stdint.h>
#include <stdio.h>

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef u8  b8;
typedef u16 b16;
typedef u32 b32;
typedef u64 b64;

typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

typedef float f32;
typedef double f64;

#define BIT(bit) (1 << (bit))
#define BIT_SET(num, bit) (num) = (num) | (1 << (bit))
#define BIT_CLEAR(num, bit) (num) = (num) & (~(1 << (bit)))
#define BIT_TOGGLE(num, bit) (num) = (num) ^ (1 << (bit))
#define HAS_BIT(num, bit) (((num) & (1 << (bit))) == (1 << (bit)))

#define FLAGS_SET(num, flags) (num) = (num) | (flags)
#define FLAGS_CLEAR(num, flags) (num) = (num) & (~(flags))
#define FLAGS_TOGGLE(num, flags) (num) = (num) ^ (flags)
#define HAS_FLAGS(num, flags) (((num) & (flags)) == (flags))

#define KiB(x) ((u64)x << (u64)10)
#define MiB(x) ((u64)x << (u64)20)
#define GiB(x) ((u64)x << (u64)30)

#if ASSERTIONS_ENABLED

	static void ReportAssertionFailure(const char* expr, const char* fileName, u32 lineNumber)
	{
		fflush(stdout);
		fprintf(stderr, "\nAssertion failed:\n\tExpression: %s\n\tFile: %s\n\tLine: %u\n", expr, fileName, lineNumber);
		fflush(stderr);
	}

	// NOTE(yarik): __debugbreak is for MSVC only
	#define ___DebugBreak() __debugbreak() //asm int 3

	#define Assert(expr)										\
		if (expr) { }											\
		else													\
		{														\
			ReportAssertionFailure(#expr, __FILE__, __LINE__);	\
			___DebugBreak();									\
		}
#else
	#define Assert(expr)
#endif

#define Max(x, y) (((x) > (y)) ? (x) : (y))
#define Min(x, y) (((x) < (y)) ? (x) : (y))

#define RoundUpToMultiple(x, y) (((x + y-1)/y)*y)
#define IsPowerOfTwo(x) (x != 0 && (x & (x - 1)) == 0)

struct Buffer
{
	u64 Size;
	u8* Data;
};

#include "Memory.h"
#include "Strings.h"
#include "Path.h"
#include "HashMap.h"

constexpr u64 Hash(const char* str, u64 size) //64-bit FNV-1a hash
{
	u64 hash = 14695981039346656037ULL;
	for (u64 i = 0; i < size; i++)
	{
		hash ^= (u8)(str[i]);
		hash *= 1099511628211ULL;
	}
	return hash;
}

template <u64 N>
constexpr u64 Hash(const char(&str)[N])
{
	return Hash(str, N - 1);
}

constexpr u64 Hash(u8* data, u64 size)
{
	return Hash((const char*)data, size);
}

constexpr u64 Hash(Buffer buffer)
{
	return Hash((const char*)buffer.Data, buffer.Size);
}

typedef u32 EntityHandle;
typedef EntityHandle PrefabHandle;
typedef u16 VertexIndex;

// ====== Props ======

#define PropType_VALUES()\
	X(CardboardBox,		1)

typedef u32 PropType;
enum PropType_
{
	PropType_Invalid = 0,

#define X(name, value) PropType_##name = value,
	PropType_VALUES()
#undef X
};

// ====== Interacts ======

#define InteractType_VALUES() \
	X(Door,		1)				// static params [ 0:door_entity ] | dynamic params [ 0:open_bool ]

typedef u32 InteractType;
enum InteractType_
{
	InteractType_Invalid = 0,

#define X(name, value) InteractType_##name = value,
	InteractType_VALUES()
#undef X
};

#define INTERACT_PARAM_COUNT 4

// ====== Entities ======

#define EntityType_VALUES()\
	X(Player,	 2)		\
	X(Geometry,  3)		\
	X(Scientist, 4)		\
	X(Waypoint,  5)		\
	X(Door,		 6)		\
	X(Room,		 7)		\
	X(Interact,  8)		\
	X(Prop,	     9)		\

typedef u32 EntityType;
enum EntityType_
{
	EntityType_Nil = 0,
	EntityType_Root = 1,
#define X(name, value) EntityType_##name = value,
	EntityType_VALUES()
#undef X
	EntityType_Count
};

#define MAX_MESHES_PER_MODEL 64

typedef u64 AssetId;

struct AssetHandle
{
	u32 Handle;

	// Must be a member
	constexpr AssetHandle& operator=(u32 value) noexcept
	{
		Handle = value;
		return *this;
	}

	// Must be a member
	constexpr explicit operator bool() const noexcept
	{
		return Handle != 0;
	}

	// Must be a member
	constexpr operator u32() const noexcept
	{
		return Handle;
	}
};
static_assert(sizeof(AssetHandle) == sizeof(u32));
static_assert(alignof(AssetHandle) == alignof(u32));

#define ASSET_NIL_HANDLE AssetHandle{ 0U }
#define ASSET_NIL_ID 0U

inline constexpr bool operator!(const AssetHandle& value) noexcept
{
	return value.Handle == 0;
}

inline constexpr bool operator==(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.Handle == rhs.Handle;
}
inline constexpr bool operator!=(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.Handle != rhs.Handle;
}

inline constexpr bool operator>(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.Handle > rhs.Handle;
}
inline constexpr bool operator>=(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.Handle >= rhs.Handle;
}
inline constexpr bool operator<(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.Handle < rhs.Handle;
}
inline constexpr bool operator<=(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.Handle <= rhs.Handle;
}

inline constexpr AssetHandle& operator++(AssetHandle& value) noexcept
{
	++value.Handle;
	return value;
}
inline constexpr AssetHandle& operator++(AssetHandle& value, i32) noexcept
{
	AssetHandle old = value;
	++value.Handle;
	return old;
}
inline constexpr AssetHandle& operator--(AssetHandle& value) noexcept
{
	--value.Handle;
	return value;
}
inline constexpr AssetHandle& operator--(AssetHandle& value, i32) noexcept
{
	AssetHandle old = value;
	--value.Handle;
	return old;
}