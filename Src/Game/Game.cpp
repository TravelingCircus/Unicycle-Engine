#include "Game.h"
#include <SDL3/SDL.h>

extern "C" __declspec(dllexport) GAME_UPDATE(UpdateGame)
{
	SDL_Log("Game updated\n");
	gameMemory->PlatformApi.PlaceholderFunction();
}