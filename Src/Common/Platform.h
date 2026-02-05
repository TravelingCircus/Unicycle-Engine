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

	PlatformApi PlatformApi;
};

#define GAME_UPDATE(name) void name(GameMemory* gameMemory)
typedef GAME_UPDATE(GameUpdate);
GAME_UPDATE(GameUpdateStub)
{
}