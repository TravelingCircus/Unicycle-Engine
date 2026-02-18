#pragma once
#include "Common.h"
#include "Platform.h"

struct Debug
{
    EntityId SelectedEntity;
};

void Debug_Update(GameMemory* gameMemory);