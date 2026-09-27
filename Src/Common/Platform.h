#pragma once
#include "CommonCore.h"
#include "Memory.h"
#include "Strings.h"

#include <glm.hpp>
#include <SDL3/SDL_thread.h>

#define PLATFORM_PLACEHOLDER_FUNCTION(name) void name()
typedef PLATFORM_PLACEHOLDER_FUNCTION(PlaceholderFunction);

struct PlatformApi
{
	PlaceholderFunction* PlaceholderFunction;
};

#define CONFIG_VERSION 3

struct Config
{
	glm::vec2 WindowSize;
	String DataPath;
	String LLMPath;
	u32 LLMModelType;
};

struct GameMemory
{
	Arena* PermanentArena;
	Arena* FrameArena;
	Arena* SerializationArena;

	Config Config;

	f32 UnscaledDeltaTimeS; // S for Seconds
	f32 DeltaTimeS;
	f32 TimeScale;

	u64 RandomState;

	bool RebootRequested;

	void* Editor;
	void* ImGuiContext;

	void* Input;
	void* World;
	void* Physics;
	void* Renderer;
	void* NavigationSettings;
	void* BehaviourTrees;
	void* LLMPlanner;
	void* Camera;
	void* Assets;
	void* LLM;
	void* Coroutines;
	SDL_Thread* LLMThread;

	PlatformApi PlatformApi;
};

#define GAME_UPDATE(name) void name(GameMemory* gameMemory)
typedef GAME_UPDATE(GameUpdate);
static GAME_UPDATE(GameUpdateStub)
{
}