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
	Arena* PermanentArena;
	Arena* FrameArena;

	f32 DeltaTime; // Seconds
	f32 UnscaledDeltaTime;
	f32 TimeScale;
	EntityHandle SceneRoot;

	void* Editor;
	void* ImGuiContext;

	void* Input;
	void* Entities;
	void* Physics;
	void* Renderer;
	void* NavigationSettings;
	void* NavMesh;
	void* AI;
	void* Camera;
	void* Assets;
	void* SceneManager;

	String DataPath;

	PlatformApi PlatformApi;
};

#define GAME_UPDATE(name) void name(GameMemory* gameMemory)
typedef GAME_UPDATE(GameUpdate);
static GAME_UPDATE(GameUpdateStub)
{
}