#pragma once
#include "Common.h"
#include "Platform.h"

struct Debug
{
    EntityId SelectedEntity;
    bool DrawUI;
};

void Debug_Update(GameMemory* gameMemory);