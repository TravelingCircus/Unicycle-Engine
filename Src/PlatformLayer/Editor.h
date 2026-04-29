#pragma once
#include "Common.h"
#include "Platform.h"
#include "AI.h"
#include "Utils.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>
#include <imgui_node_editor.h>

namespace ImNode = ax::NodeEditor;

typedef u32 GizmoId;

enum GizmoAxes
{
    GizmoAxis_X   = BIT(27),
    GizmoAxis_Y   = BIT(28),
    GizmoAxis_Z   = BIT(29),
    GizmoAxis_XY  = GizmoAxis_X | GizmoAxis_Y,
    GizmoAxis_YZ  = GizmoAxis_Y | GizmoAxis_Z,
    GizmoAxis_ZX  = GizmoAxis_Z | GizmoAxis_X,
    GizmoAxis_XYZ = GizmoAxis_X | GizmoAxis_Y | GizmoAxis_Z,
};

enum GizmoType
{
    GizmoType_TranslationHandle = 1,
    GizmoType_RotationHandle = 2,
};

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

    GizmoType ActiveHandleType;

    struct
    {
        GizmoId ActiveHandleId;

        bool Dragging;
        u32 AxisMask;
        glm::vec3 DragStartIntersect;
        Plane DragPlane;

    } TranslationHandle;

    struct
    {
        GizmoId ActiveHandleId;

        bool Dragging;
        u32 AxisMask;
        glm::quat StartRotation;
        glm::vec3 PressPosition;
        glm::vec3 DragStartIntersect;
        Plane DragPlane;

    } RotationHandle;

    AIEditor AIEditor;
};

void Editor_Init(GameMemory* gameMemory);
void Editor_Update(GameMemory* gameMemory);

// WISDOM(nashik): Gizmos use the same id-picking render texture as normal entities.
//                 This nessecitates a special structure for gizmo IDs.
//				   0  - 23: Actual Id
//				   24 - 26:	GizmoType
//				   27 - 29: X, Y, Z Flags
//                 30:      [not used]
//				   31:		Always 1 to distinguish them from normal entities

#define TRANSFORM_HANDLE_VERTICAL_SCREEN_FRACTION 0.075f

bool Editor_TranslationHandle(GizmoId gizmoId, glm::vec3* position, glm::quat rotation = glm::identity<glm::quat>());
bool Editor_RotationHandle(GizmoId gizmoId, glm::vec3 position, glm::quat* rotation);