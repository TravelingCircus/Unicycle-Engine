#pragma once
#include "CommonInclude.h"

GAME_START(Game_Start);
GAME_UPDATE(Game_Update);

void Game_LockDoor(EntityHandle doorHandle);
void Game_UnlockDoor(EntityHandle doorHandle);
void Game_WobbleLockError(EntityHandle doorHandle);
void Game_InteractWithDoor(EntityHandle doorHandle);
void Game_InteractWithLightSwitch(EntityHandle interactHandle);
void Game_PackBox(EntityHandle boxHandle, EntityHandle propHandle);
void Game_UnpackBox(EntityHandle boxHandle);
void Game_TakeProp(EntityHandle holderHandle, EntityHandle propHandle);
void Game_DropProp(EntityHandle holderHandle);