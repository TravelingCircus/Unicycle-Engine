#pragma once
#include "Common.h"
#include "Platform.h"
#include "AI.h"

struct Debug
{
    EntityId SelectedEntity;
    bool DrawUI;

    struct
    {
        BehaviourTreeTemplate* SelectedTemplate;
        char RenameFieldBuffer[AI_TREE_NAME_MAX_LENGTH + 1];
    } AIEditor;
};

void Debug_Update(GameMemory* gameMemory);