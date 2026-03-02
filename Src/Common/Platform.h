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

	void* Input;
	void* Entities;
	void* NavigationSettings;
	void* NavMesh;

	PlatformApi PlatformApi;
	
	void* Debug;
	void* ImGuiContext;
};

#define GAME_UPDATE(name) void name(GameMemory* gameMemory)
typedef GAME_UPDATE(GameUpdate);
static GAME_UPDATE(GameUpdateStub)
{
}