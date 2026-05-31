#pragma once
#include "Common.h"
#include <glm.hpp>

#define PLATFORM_PLACEHOLDER_FUNCTION(name) void name()
typedef PLATFORM_PLACEHOLDER_FUNCTION(PlaceholderFunction);

struct PlatformApi
{
	PlaceholderFunction* PlaceholderFunction;
};

#define CONFIG_VERSION 1

struct Config
{
	glm::vec2 WindowSize;
	String DataPath;
};

struct GameMemory
{
	Arena* PermanentArena;
	Arena* FrameArena;

	Config Config;

	f32 DeltaTime; // Seconds
	f32 UnscaledDeltaTime;
	f32 TimeScale;
	EntityHandle SceneRoot;

	u64 RandomState;

	bool RebootRequested;

	void* Editor;
	void* ImGuiContext;

	void* Input;
	void* World;
	void* Physics;
	void* Renderer;
	void* NavigationSettings;
	void* NavMesh;
	void* AI;
	void* Camera;
	void* Assets;
	void* SceneManager;

	PlatformApi PlatformApi;
};

#define GAME_UPDATE(name) void name(GameMemory* gameMemory)
typedef GAME_UPDATE(GameUpdate);
static GAME_UPDATE(GameUpdateStub)
{
}