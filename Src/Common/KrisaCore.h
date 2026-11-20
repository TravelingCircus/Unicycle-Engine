#pragma once
#include "CommonCore.h"
#include "Strings.h"

typedef u32 EntityHandle;
typedef EntityHandle PrefabHandle;

// ====== Entities ======

#define EntityType_VALUES()\
	X(Player,	2) \
	X(Geometry,	3) \
	X(Agent,	4) \
	X(Waypoint,	5) \
	X(Door,		6) \
	X(Room,		7) \
	X(Interact,	8) \
	X(Prop,		9) \
	X(Light,	10)

typedef u32 EntityType;
enum EntityType_
{
	EntityType_Nil = 0,
	EntityType_Root = 1,
#define X(name, value) EntityType_##name = value,
	EntityType_VALUES()
#undef X
	EntityType_COUNT
};

String EntityType_ToString(EntityType type);

// ====== Props ======

#define PropType_VALUES() \
	X(CardboardBox,	1) \
	X(Key,			2) \
	X(Apple,		3) \
	X(Banana,		4)

typedef u32 PropType;
enum PropType_
{
	PropType_Invalid = 0,
#define X(name, value) PropType_##name = value,
	PropType_VALUES()
#undef X
	PropType_COUNT
};

String PropType_ToString(PropType type);

// ====== Interacts ======

#define InteractType_VALUES() \
	X(Door,			1) /* static params [ 0:door_entity ] | dynamic params [ 0:open_bool ] */ \
	X(LightSwitch,	2) /* static params [ 0-3:light_entity ] | dynamic params [ 0:enable_bool ] */

typedef u32 InteractType;
enum InteractType_
{
	InteractType_Invalid = 0,
#define X(name, value) InteractType_##name = value,
	InteractType_VALUES()
#undef X
	InteractType_COUNT
};

String InteractType_ToString(InteractType type);

#define INTERACT_PARAM_COUNT 4

#define MAX_MESHES_PER_MODEL 64

typedef u16 VertexIndex;

typedef u64 AssetId;

struct AssetHandle
{
	u32 U32;

	// Must be a member
	constexpr AssetHandle& operator=(u32 value) noexcept
	{
		U32 = value;
		return *this;
	}

	// Must be a member
	constexpr explicit operator bool() const noexcept
	{
		return U32 != 0;
	}

	// Must be a member
	constexpr operator u32() const noexcept
	{
		return U32;
	}
};
static_assert(sizeof(AssetHandle) == sizeof(u32));
static_assert(alignof(AssetHandle) == alignof(u32));

#define ASSET_NIL_HANDLE AssetHandle{ 0U }
#define ASSET_NIL_ID 0U

#define Variant32_VALUES()\
		X(Entity, 1, EntityHandle)	\
		X(Float,  2, f32		 )	\
		X(Int,	  3, i32		 )	\
		X(Bool,	  4, b32		 )	\

typedef u32 Variant32Type;
enum Variant32Type_
{
	Variant32Type_Invalid = 0,

#define X(name, value, type) Variant32Type_##name = value,
	Variant32_VALUES()
#undef X

	Variant32Type_COUNT_PLUS_ONE,
	Variant32Type_COUNT = Variant32Type_COUNT_PLUS_ONE - 1,
};

union Variant32
{
#define X(name, value, type) type name;
	Variant32_VALUES()
#undef X
};

#define AI_MOVE_DISTANCE_THRESHOLD 0.025f

inline constexpr bool operator!(const AssetHandle& value) noexcept
{
	return value.U32 == 0;
}

inline constexpr bool operator==(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.U32 == rhs.U32;
}
inline constexpr bool operator!=(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.U32 != rhs.U32;
}

inline constexpr bool operator>(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.U32 > rhs.U32;
}
inline constexpr bool operator>=(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.U32 >= rhs.U32;
}
inline constexpr bool operator<(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.U32 < rhs.U32;
}
inline constexpr bool operator<=(const AssetHandle& lhs, const AssetHandle& rhs) noexcept
{
	return lhs.U32 <= rhs.U32;
}

inline constexpr AssetHandle& operator++(AssetHandle& value) noexcept
{
	++value.U32;
	return value;
}
inline constexpr AssetHandle& operator++(AssetHandle& value, i32) noexcept
{
	AssetHandle old = value;
	++value.U32;
	return old;
}
inline constexpr AssetHandle& operator--(AssetHandle& value) noexcept
{
	--value.U32;
	return value;
}
inline constexpr AssetHandle& operator--(AssetHandle& value, i32) noexcept
{
	AssetHandle old = value;
	--value.U32;
	return old;
}