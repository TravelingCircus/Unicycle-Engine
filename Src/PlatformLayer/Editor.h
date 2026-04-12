#pragma once
#include "Common.h"
#include "Platform.h"
#include "AI.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>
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

struct Editor
{
    EntityHandle SelectedEntity;
    
    bool ControlCamera;
    bool ControlPlayer;
    bool ControlAI;

    bool DrawColliders;
    bool DrawUI;

    struct
    {
        u64 ActiveHandleId;
        bool Dragging;
        glm::vec3 DragStartPosition;
    } TranslationHandle;
    


    AIEditor AIEditor;
};

void Editor_Init(GameMemory* gameMemory);
void Editor_Update(GameMemory* gameMemory);

bool Editor_TranslationHandle(u64 handleId, glm::vec3* position, glm::quat orientation = glm::identity<glm::quat>());