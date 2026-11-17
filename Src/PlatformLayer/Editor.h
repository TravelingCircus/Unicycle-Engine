#pragma once
#include "CommonInclude.h"
#include "Utils.h"
#include "Entity.h"
#include "Assets.h"
#include "BehaviourTree.h"
#include "LLM.h"

#include <glm.hpp>
#include <SDL3/SDL_Time.h>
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

enum GizmoType // 0 - Invalid; 7 - MaxValue
{
    GizmoType_TranslationHandle  = 1,
    GizmoType_RotationHandle     = 2,

    GizmoType_RoomVertexHandle   = 5,
    GizmoType_RoomEdgeHandle     = 6,
};

enum AIEditorMode
{
    AIEditorMode_Template,
    AIEditorMode_Instance
};

struct AIEditor
{
    AIEditorMode Mode;
    AIEditorMode ModeDeferred;

    BehaviourTreeTemplate* SelectedTemplate;
    BehaviourTreeTemplate* TemplateToOpenDeferred;

    bool SkipOneFrame;

    char RenameFieldBuffer[AI_TREE_NAME_MAX_LENGTH + 1];
    bool TemplateLoadFrame;
    ImNode::EditorContext* NodeEditorContext;
    
    ImVec4 NodeOverrideColor;

    struct
    {
        bool Requested;
        PropType* Current;
    } PropTypeComboContext;

    struct
    {
        bool Requested;
        EntityType* Current;
    } EntityTypeComboContext;

    struct
    {
        ImGuiID Id;
        bool Requested;
        EntityType Type;
        EntityComponentFlags RequiredComponents;
        EntityHandle* Current;
    } EntityComboContext;

    struct
    {
        bool Requested;
        BlackboardIndex* Current;
        BehaviourTreeTemplate* Template;
    } BlackboardVariableComboContext;
};

struct MaterialEditor
{
    AssetHandle SelectedMaterial;
    Material SelectedMaterialCopy;
    bool DuplicateSelectedMaterial;
    bool HighlightAllEntities;

#define MATERIAL_EDITOR_FILE_PATH_MAX_COUNT 256
    char* FilePathBuffer;
    bool RefillFilePathBufferWithConfigDataPath;
    bool FilePathAlreadyExists;
};

struct AssetViewer
{
    AssetHandle SelectedAsset;
    u64 SelectedAssetTypesFlags;
};

struct LLMChat
{
    LLMParams EditorParams;

#define LLM_CHAT_MAX_PROMPT_SIZE 512
    char PromptBuffer[LLM_CHAT_MAX_PROMPT_SIZE];

#define LLM_CHAT_MAX_SYSTEM_PROMPT_SIZE 512
    char SystemPromptBuffer[LLM_CHAT_MAX_SYSTEM_PROMPT_SIZE];
    String SystemPrompt;
};

struct PerformanceMonitor
{
    bool CollectData;

    // CONSIDER(yarik): Add SDL_DateTime Timestamps (Collection Cost: 7-10 us)

    struct
    {
        f32* Samples;
        u32 SampleCount;
        u32 LastSampleIndex;
    } DeltaTime;

    struct
    {
        f32* Samples;
        u32 SampleCount;
        u32 LastSampleIndex;
    } FrameArena;
};

typedef u32 FindAndReplaceMode;
enum FindAndReplaceMode_
{
    FindAndReplaceMode_Material,
    FindAndReplaceMode_Prefab,
    FindAndReplaceMode_COUNT
};

struct FindAndReplaceLogEntry
{
    u32 ReplacedCount;
    SDL_DateTime Timestamp;

    String ModeName;

    String WorldName;

    AssetHandle ToFindHandle;
    AssetHandle ToReplaceHandle;
    String ToFindName;
    String ToReplaceName;
};

struct FindAndReplace
{
    FindAndReplaceMode SelectedMode;

    AssetHandle ToFindHandle;
    AssetHandle ToReplaceHandle;

#define FIND_AND_REPLACE_LOG_MAX_COUNT 32
    u32 LogCount;
    FindAndReplaceLogEntry* Log;
};

struct AIDebugger
{
    EntityHandle AgentHandle;
    EntityHandle SelectedRoomHandle;
    EntityHandle SelectedEntityHandle;

    u64 SelectedTransactionId;
    u64 SelectedStageId;

    bool HighlightRoom;
    bool HighlightEntity;
    bool SaveConversationsToDisk; // FIXME(yarik): This is very stupid, and obviously, shouldn't be here, but it works for now
};

struct AgentInteraction
{
    EntityHandle Agent;
    
    String Goal;

#define AGENT_INTERACTION_GOAL_BUFFER_MAX_COUNT 1024
    u32 GoalBufferCount;
    u8 GoalBuffer[AGENT_INTERACTION_GOAL_BUFFER_MAX_COUNT];
};

#define EditorWindowType_VALUES() \
	X(Hierarchy,             1) \
	X(Inspector,             2) \
	X(Navigation,            3) \
	X(WorldInfo,             4) \
	X(AIEditor,              5) \
	X(Prefabs,               6) \
	X(Config,                7) \
	X(MaterialEditor,        8) \
	X(AssetViewer,           9) \
	X(LLMChat,              10) \
	X(PerformanceMonitor,   11) \
	X(FindAndReplace,       12) \
	X(AIDebugger,           13) \
	X(AgentInteraction,     14) \

enum EditorWindowType
{
    EditorWindowType_Invalid = 0,
#define X(name, value) EditorWindowType_##name = value,
    EditorWindowType_VALUES()
#undef X
    EditorWindowType_Count
};
static_assert(EditorWindowType_Count <= 32); // TODO(nashik): replace with custom macro

String EditorWindowType_ToString(EditorWindowType value);

struct EditorWindow
{
    EditorWindowType Type;
    bool Open;
};

typedef u32 EditorMode;
enum EditorMode_
{
    EditorMode_Normal,
    EditorMode_Rooms,
};

struct Editor
{
    EditorMode Mode;

    u32 IdPickBufferValue;
    Ray CameraRay;

    bool PassthroughMouseInput;
    bool PassthroughKeyboardInput;

    bool SelectedEntityLocked;
    bool SelectedEntityChanged;
    EntityHandle SelectedEntity;
    EntityHandle SelectedEntityDeferred;
    EntityHandle SelectedEntityPreviousFrame;

    struct
    {
        bool Active;
        EntityType ExpectedType;
        EntityComponentFlags RequiredComponents;
        EntityHandle* HandleSetReference;
    } PickingEntity;
    
    bool FocusViewportInNextFrame;
    
    f32 CameraSensitivity;
    f32 CameraDrag;
    f32 CameraAcceleration;
    f32 CameraSpeedMin;
    f32 CameraSpeedMax;
    glm::vec3 CameraVelocity;

    bool DrawOffMeshConnections;
    bool DrawColliders;
    bool DrawLightGizmos;
    bool DrawBasisVectors;
    bool DrawUI;

    f32 WorldModeChangeTimestampSeconds;

    ImVec4 AccentColor;

    EditorWindow Windows[EditorWindowType_Count];

    Config ConfigEdited;
    Config ConfigApplied;

    GizmoType ActiveHandleType;

    bool TransformHandleWorldSpace;

    struct
    {
        GizmoId ActiveHandleId;

        bool Dragging;
        u32 AxisMask;
        glm::vec3 DragStartIntersect;
        glm::vec3 DragStartView;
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

    struct
    {
        GizmoId ActiveHandleId;

        bool Dragging;
        glm::vec3 DragStartIntersect;
        glm::vec3 DragStartPosition;

    } VertexHandle2D;

    struct
    {
        f32 LastEdgeClickTime;

    } RoomEditor;

    struct
    {
        Camera Camera;
    } Normal;

    struct
    {
        Camera Camera;
    } Rooms;

    AIEditor AIEditor;
    MaterialEditor MaterialEditor;
    AssetViewer AssetViewer;
    LLMChat LLMChat;
    PerformanceMonitor PerformanceMonitor;
    FindAndReplace FindAndReplace;
    AIDebugger AIDebugger;
    AgentInteraction AgentInteraction;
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

#define TRANSFORM_HANDLE_VERTICAL_SCREEN_FRACTION 0.1f

bool Editor_2DVertexHandle(GizmoId gizmoId, glm::vec2* position, Material* material = nullptr, bool fireOnRelease = false);
bool Editor_TranslationHandle(GizmoId gizmoId, glm::vec3* position, glm::quat rotation = glm::identity<glm::quat>());
bool Editor_RotationHandle(GizmoId gizmoId, glm::vec3 position, glm::quat* rotation);

bool Editor_Picking_IsEntitySuitable(Entity* entity);

String GetConfigFilePath(Arena* arena = nullptr);