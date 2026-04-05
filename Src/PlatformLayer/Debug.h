#pragma once
#include "Common.h"
#include "Platform.h"
#include "AI.h"

#include <imgui_node_editor.h>

namespace ImNode = ax::NodeEditor;

struct AIEditor
{
    BehaviourTreeTemplate* SelectedTemplate;
    BehaviourTreeTemplate* TemplateToOpenDeferred;

    char RenameFieldBuffer[AI_TREE_NAME_MAX_LENGTH + 1];
    bool TemplateLoadFrame;
    ImNode::EditorContext* NodeEditorContext;
};

struct Debug
{
    EntityId SelectedEntity;
    
    bool ControlCamera;
    bool ControlPlayer;
    bool ControlAI;

    bool DrawColliders;
    bool DrawUI;

    AIEditor AIEditor;
};

void Debug_Init(GameMemory* gameMemory);
void Debug_Update(GameMemory* gameMemory);