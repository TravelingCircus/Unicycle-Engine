#pragma once
#include "Common.h"
#include "Platform.h"
#include "AI.h"

#include <imgui_node_editor.h>

namespace ImNode = ax::NodeEditor;

struct Debug
{
    EntityId SelectedEntity;
    bool DrawUI;

    struct
    {
        BehaviourTreeTemplate* SelectedTemplate;
        char RenameFieldBuffer[AI_TREE_NAME_MAX_LENGTH + 1];

        ImNode::EditorContext* NodeEditorContext;
    } AIEditor;
};

void Debug_Init(GameMemory* gameMemory);
void Debug_Update(GameMemory* gameMemory);