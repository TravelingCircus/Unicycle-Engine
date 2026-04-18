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
	EntityHandle SceneRoot;

	void* Editor;
	void* ImGuiContext;

	void* Input;
	void* Entities;
	void* Physics;
	void* NavigationSettings;
	void* NavMesh;
	void* AI;
	void* Camera;

	PlatformApi PlatformApi;
};

#define GAME_UPDATE(name) void name(GameMemory* gameMemory)
typedef GAME_UPDATE(GameUpdate);
static GAME_UPDATE(GameUpdateStub)
{
}