#pragma once
#include "CommonInclude.h"

GAME_START(Game_Start);
GAME_UPDATE(Game_Update);

void Game_InteractWithDoor(EntityHandle doorHandle);
void Game_InteractWithLightSwitch(EntityHandle interactHandle);
void Game_TakeProp(EntityHandle holderHandle, EntityHandle propHandle);
void Game_DropProp(EntityHandle holderHandle);