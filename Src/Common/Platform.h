#pragma once
#include "Common.h"

#define PLATFORM_PLACEHOLDER_FUNCTION(name) void name()
typedef PLATFORM_PLACEHOLDER_FUNCTION(PlaceholderFunction);

struct PlatformApi
{
	PlaceholderFunction* PlaceholderFunction;
};

struct GameMemory
{
	Memory::Arena* PermanentArena;
	Memory::Arena* FrameArena;

	f32 DeltaTimeSeconds;

	EntityId SceneRoot;//TODO(nashik): this assumes there will be exactly one root level object in the scene, which won't be the case.
	void* Entities;
	bool* UsedEntities;
	u64* EntityCount;

	void* Debug;
	void* ImGuiContext;

	void* Input;
	void* Physics;

	PlatformApi PlatformApi;
};

#define GAME_UPDATE(name) void name(GameMemory* gameMemory)
typedef GAME_UPDATE(GameUpdate);
static GAME_UPDATE(GameUpdateStub)
{
}