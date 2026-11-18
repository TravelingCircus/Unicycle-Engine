#pragma once
#include "CommonInclude.h"
#include "Utils.h"

#include "Assets.h"
#include "Physics.h"
#include "Navigation.h"
#include "AI.h"
#include "BehaviourTree.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

#define MAX_ENTITIES 2048
#define MAX_PREFAB_ENTITIES 2048

void World_Init(GameMemory* gameMemory);

// ====== Transform ======

struct Transform
{
	glm::vec3 Position;
	glm::quat Rotation;
	glm::vec3 Scale;
};

void Entity_UpdateWorldTRSRecursive(EntityHandle handle);
glm::mat4x4 Entity_BuildLocalTRS(EntityHandle handle);
glm::mat4x4 Entity_BuildWorldTRS(EntityHandle handle);
void Entity_SetWorldTransform(EntityHandle handle, glm::mat4x4* worldTransform);
Transform Entity_GetWorldPose(EntityHandle handle); // NOTE(nashik): "pose" here means world position, world rotation and uniform scale
void Entity_SetWorldPose(EntityHandle handle, Transform worldPose);
glm::mat4x4 Transform_ToTRSMatrix(Transform* transform);

// ====== Components ======

typedef u32 EntityComponentFlags;
enum EntityComponentFlags_
{
	EntityComponentFlags_None		= 0,
	EntityComponentFlags_Renderer	= BIT(0),
	EntityComponentFlags_Rigidbody	= BIT(1),
	EntityComponentFlags_AI			= BIT(2),
};

typedef u32 DoorType;
enum DoorType_
{
	DoorType_None,
	DoorType_Default,
	DoorType_RatDoor,
	DoorType_COUNT
};
String DoorType_ToString(DoorType type);

typedef u32 RoomType;
enum RoomType_
{
	RoomType_None,
	RoomType_COUNT
};
String RoomType_ToString(RoomType type);

typedef u32 CameraType;
enum CameraType_
{
	CameraType_Perspectice,
	CameraType_Orthographic,
};

struct Camera
{
	CameraType Type;

	glm::vec3 Position;
	glm::quat Orientation;

	union
	{
		struct
		{
			f32 FovDegrees;
		} Perspective;

		struct
		{
			f32 Size;
		} Orthographic;
	};

	Rect Viewport;
	bool RenderToSwapchain;
};

typedef u32 LightType;
enum LightType_
{
	LightType_Directional,
	LightType_Point,
	LightType_Spot,
	LightType_COUNT
};
String LightType_ToString(LightType type);

// NOTE(nashik): Should mirror the glsl struct. DO NOT REORDER
struct Light
{
	LightType Type;
	f32 Radius;
	f32 InnerAngle;
	f32 OuterAngle;
	glm::vec3 Position;
	u32 Padding;
	glm::vec3 Direction;
	u32 ShadowMapIndex;
	glm::vec4 Color;
	glm::mat4x4 ShadowMapPVMatrix;
	LightLayers Layers;
	u32 __padding[3];
};

// ====== Entity ======

String PropType_ToString(PropType type);

String EntityType_ToString(EntityType type);

typedef u32 EntityFlags;
enum EntityFlags_
{
	EntityFlags_None = 0,

	EntityFlags_Prefab = BIT(5),
	EntityFlags_PrefabInstance = BIT(6),
};

// WISDOM(nashik): EntityHandle bit structure
//				   0  - 21: Index
//				   22 - 29: Generation
//				   30:		[not used]
//				   31:		Prefab Flag

#define PREFAB_BIT 31
#define PREFAB_MASK BIT(31)

#define ENTITY_IDX_BITS 22
#define ENTITY_IDX_MASK ((1 << ENTITY_IDX_BITS) - 1)

#define ENTITY_GEN_BITS 8
#define ENTITY_GEN_MASK ((1 << ENTITY_GEN_BITS) - 1)

#define ENTITY_IDX(handle) ((handle) & ENTITY_IDX_MASK)
#define ENTITY_GEN(handle) (((handle) >> ENTITY_IDX_BITS) & ENTITY_GEN_MASK)
#define ENTITY_PREFAB(handle) ((handle) & PREFAB_MASK)

#define ENTITY_SET_IDX(handle, value) (handle) = ((handle) & (~ENTITY_IDX_MASK)) | ((value) & ENTITY_IDX_MASK)
#define ENTITY_SET_GEN(handle, value) (handle) = ((handle) & (~(ENTITY_GEN_MASK << ENTITY_IDX_BITS))) | (((value) & ENTITY_GEN_MASK) << ENTITY_IDX_BITS)
#define ENTITY_SET_PREFAB(handle, value) (handle) = (((handle) & (~PREFAB_MASK)) | ((value) << PREFAB_BIT))

#define ENTITY_NIL_HANDLE 0
#define PREFAB_NIL_HANDLE PREFAB_MASK

struct Entity
{
	EntityHandle Handle;

	String Name;

	EntityHandle Parent;
	EntityHandle FirstChild;
	EntityHandle PrevSibling;
	EntityHandle NextSibling;

	u8 DATA_FIELDS_START; // NOTE(yarik): Data Fields are copied on Cloning

	EntityType Type;
	EntityFlags Flags;
	AssetId PrefabId;

	bool Enabled;

	Transform Transform;
	glm::mat4x4 WorldTRS;
	glm::vec3 WorldLossyScale;

	EntityComponentFlags Components;

	struct
	{
		AssetHandle Model;
		u64 MaterialsCount;
		AssetHandle Materials[MAX_MESHES_PER_MODEL];
		
		LightLayers LightLayers;
	} Graphics;

	struct
	{
		RigidbodyType BodyType;
		Collider Collider;

		void* Ptr; // SHOULD NOT BE CLONED
	} Rigidbody;

	struct
	{
		bool IsActive;
		BehaviourTree BehaviourTree; // SHOULD NOT BE CLONED (Except for TemplateId)

		u32 CurrentWaypoint; // SHOULD NOT BE CLONED

#define ENTITY_AI_MAX_NODE_OVERRIDES_COUNT 16
		u32 NodeOverridesCount;
		AINode NodeOverrides[ENTITY_AI_MAX_NODE_OVERRIDES_COUNT];

#define ENTITY_AI_MAX_PATH_COUNT 64
		i32 CurrentPathPoint; // SHOULD NOT BE CLONED
		NavigationPath CurrentPath; // SHOULD NOT BE CLONED

		// New AI System
		WorldModel WorldModel; // SHOULD NOT BE CLONED
		AIPlan* Plan; // SHOULD NOT BE CLONED
		
		u32 ActionsPlayed;

#define ENTITY_AI_MAX_RECENT_ACTIONS_COUNT 5
		AIAction RecentActions[ENTITY_AI_MAX_RECENT_ACTIONS_COUNT];

		String Goal;
		String PlanningQuestion;
		String AssessmentQuestion;

		bool IsGoalAchieved;

		void* History;
		void* PlanningConversation;
		void* AssessmentConversation;

		String Strategy;
		bool UseStrategy;
		bool UseLLMPlanning;
	} AI;

	union
	{
		struct
		{
			DoorType Type;

			f32 PointsRadius;
			glm::vec3 OffMeshLinkA; // Local position
			glm::vec3 OffMeshLinkB;
			OffMeshConnectionDirection ConnectionDirection;

			EntityHandle RoomA;
			EntityHandle RoomB;

			bool IsOpen;
			bool IsLocked;
			bool IsChangingState;
			bool InvertDoorOpeningDirection;

			glm::vec3 OpenPositionOffset;

			EntityHandle LockHandle;
			EntityHandle InteractHandle;
			
			glm::vec3 LockOriginalPosition;
			glm::quat LockOriginalRotation;
			
			glm::vec3 LockArmOriginalPosition;
			glm::quat LockArmOriginalRotation;
		} Door;

#define ROOM_MAX_DOORS_COUNT 8
#define ROOM_MAX_VERTICES_COUNT 32
		struct
		{
			RoomType Type;

			u32 DoorsCount;
			EntityHandle Doors[ROOM_MAX_DOORS_COUNT];

			u32 VerticesCount;
			glm::vec2 Vertices[ROOM_MAX_VERTICES_COUNT];

			b32 Triangulated; // NOTE(nashik): the number of triangles is equal to vertex count - 2
			glm::uvec3 Triangles[ROOM_MAX_VERTICES_COUNT-2];
		} Room;

		struct
		{
			InteractType Type;
			Variant32 ParamsStatic[INTERACT_PARAM_COUNT];
			Variant32 ParamsDynamic[INTERACT_PARAM_COUNT];
		} Interact;

		struct
		{
			PropType Type;
			bool IsAnimating;

			union
			{
				struct
				{
					EntityHandle TargetDoor; // NOTE(yarik): If (TargetDoor == NIL) - Key unlocks any door
				} Key;

				struct
				{
					EntityHandle ContainedProp;
				} CardboardBox;
			};
		} Prop;

		Light Light;

	} Data;

	bool Alive;
	EntityHandle HeldProp;

#define ENTITY_MOVE_SPEED_FAST 3.0f
#define ENTITY_MOVE_SPEED_NORMAL 2.25f
#define ENTITY_MOVE_SPEED_SLOW 1.75f
	f32 MoveSpeed;
	
#define ENTITY_INTERACTION_RANGE_NORMAL 1.75f
	f32 InteractionRange;

	u8 DATA_FIELDS_END;
};

Entity* Entity_CreateDetached(EntityType type, String name = String{});
void Entity_InitExternalSystems(EntityHandle handle);
void Entity_DisposeExternalSystems(EntityHandle handle);
EntityHandle Entity_Clone(EntityHandle originalHandle);
Entity* Entity_Add(EntityType type, String name = String{}, EntityHandle parent = ENTITY_NIL_HANDLE);
void Entity_Remove(EntityHandle handle);
void Entity_RemoveChildren(EntityHandle entityHandle);
Entity* Entity_Get(EntityHandle handle);
Entity* Entity_GetByName(String name);
void Entity_ForceInsert(Entity* entity);

EntityHandle Entity_FindRoom(EntityHandle entityHandle);
EntityHandle Entity_FindRoom(glm::vec2 flatPosition);
bool Entity_RoomContains(EntityHandle roomHandle, glm::vec2 flatPosition);

void Entity_Hierarchy_InsertBefore(EntityHandle entityHandle, EntityHandle beforeHandle, bool preserveWorldTransform = true);
void Entity_Hierarchy_InsertAfter(EntityHandle entityHandle, EntityHandle afterHandle, bool preserveWorldTransform = true);
void Entity_Hierarchy_InsertAsFirstChild(EntityHandle entityHandle, EntityHandle parentHandle, bool preserveWorldTransform = true);
void Entity_Hierarchy_InsertAsLastChild(EntityHandle entityHandle, EntityHandle parentHandle, bool preserveWorldTransform = true);

// ====== Entity Iterator ======

enum EntityIteratorType
{
	EntityIteratorType_Linear,
	EntityIteratorType_Hierarchical,
	EntityIteratorType_ReversedLinear,
};

typedef u32 EntityIteratorFlags;
enum EntityIteratorFlags_
{
	EntityIteratorFlags_None = 0,
	EntityIteratorFlags_DoNotSkipStartingEntity = BIT(1),

	EntityIteratorFlags_Linear_PLACEHOLDER = BIT(2),

	EntityIteratorFlags_Hierarchical_SkipDisabled = BIT(2), // TODO(yarik): Make available for all types of iterators?

	EntityIteratorFlags_ReversedLinear_PLACEHOLDER = BIT(2),
};

struct EntityIterator
{
	EntityIteratorType Type;
	EntityIteratorFlags Flags;
	EntityHandle StartingHandle;
	EntityHandle Current;

	bool ProcessedStartingEntity;

	union
	{
		struct
		{

		} Linear;

		struct
		{
			// NOTE(yarik): Needed for any parent down the tree to move on to a next sibling
			//				when it is done with it's children, so it won't enter an endless loop
			bool Popped;
		} Hierarchical;

		struct
		{

		} ReversedLinear;
	};
};

EntityIterator Entity_Iterator(EntityIteratorType type, EntityIteratorFlags flags = EntityIteratorFlags_None, EntityHandle startingHandle = ENTITY_NIL_HANDLE);
bool Entity_IteratorNext(EntityIterator* iterator);
void Entity_IteratorSkipCurrentChildren(EntityIterator* iterator);

// ====== World ======

struct WorldInfo
{
	u64 Id;
	String Name;
};

enum WorldCommandType
{
	WorldCommand_None = 0,
	WorldCommand_Load,
	WorldCommand_Save,
	WorldCommand_New,
	WorldCommand_Reload,
	WorldCommand_SwitchMode,
};

struct WorldCommand
{
	WorldCommandType Type;

	union
	{
		struct
		{
			u64 Target;
		} Load;

		struct
		{
			String Name;
		} New;
	};
};

enum WorldMode
{
	WorldMode_Edit,
	WorldMode_Play,
};

struct World
{
	WorldMode WorldMode;

	bool Started;

	WorldInfo Info;

	WorldCommand DeferredCommand;

	EntityHandle Root;
	u32 EntitiesCount;
	u32 NextFreeIndex;
	u32 FurthermostEntityIndex;
	Entity* Entities;

	// WISDOM(nashik): Deletion of prefab entities is not allowed (at least for now) as they are unlikely to be created and destroyed in a loop.
	//	  			   So the PrefabEntities array is dence and the next free slot is always PrefabEntityCount;
	//
	// 				   Prefab IDs have their last bit set to 1 to catch the cases where they are dereferenced as normal entities and vice versa.
	u32 PrefabEntityCount;
	Entity* PrefabEntities;

	NavMesh* NavMesh;

	// NOTE(yarik): Partially filled mesh. Doesn't store pointers to vertex/normal/uv/index buffers
	bool DrawPolyMeshDetail;
	Mesh PolyMeshDetailMesh;

	// ===== Game Related =====

	bool ControlPlayer;
	bool ControlCamera;
	bool ControlAI;

	EntityHandle Player;
	EntityHandle ControlledEntity;
};

WorldInfo* World_ListAllWorlds(Arena* arena, u64* outCount);

void World_SubmitCommand(WorldCommand command);
void World_HandleDeferredCommand();

// ====== Prefabs ======

PrefabHandle Prefab_AddEmpty();
PrefabHandle Prefab_AddIntoHierarchy(AssetId prefabId, PrefabHandle parentHandle); // NOTE(nashik): Parent can be any entity from a prefab tree
Asset* Prefab_CreateAsset(AssetId id, String name, String dataRelativeFilePath, bool isMutable);
AssetId Prefab_Pack(EntityHandle entityHandle);
AssetId Prefab_Overwrite(EntityHandle entityHandle, AssetId prefabToOverwrite);
Entity* Prefab_Get(PrefabHandle prefabHandle);
EntityHandle Prefab_Instantiate(PrefabHandle prefabHandle);
void Prefab_UpdateAllInstances(AssetId prefabId);
void Prefab_UpdateAllInstancesInWorld();
void Prefab_Unpack(EntityHandle entityHandle);
u64 Prefab_CountEntities(PrefabHandle prefabHandle);

// TODO(yarik): Merge with EntityIterator?
struct PrefabIterator
{
	PrefabHandle CurrentHandle;
	Entity* Current;
};

PrefabIterator Prefab_Iterator(PrefabHandle prefabHandle);
bool Prefab_IteratorNext(PrefabIterator* iterator);

// ==================== COROUTINES ====================

enum CoroutineStatus
{
	CoroutineStatus_Submitted,
	CoroutineStatus_InProgress,
	CoroutineStatus_Completed,
};

#define COROUTINE(name) bool name(void* dataPtr)
#define COROUTINE_IMPL [](void* dataPtr) -> bool
typedef COROUTINE(CoroutineFunction);

struct Coroutine
{
	u64 Id;
	CoroutineStatus Status;

	EntityHandle AttachedEntity;

#define COROUTINE_NAME_SIZE 32
	String Name;
	u8 NameBuffer[COROUTINE_NAME_SIZE];

	Coroutine* Prev;
	Coroutine* Next;

	CoroutineFunction* Function;

#define COROUTINE_DATA_SIZE 128
	alignas(16) u8 Data[COROUTINE_DATA_SIZE];
};

struct CoroutineList
{
	Coroutine* First;
	Coroutine* Last;

	u64 Count;
};

struct Coroutines
{
	Pool* CoroutinePool;
	CoroutineList List;
};

void Coroutine_Init();

#define Coroutine_Start(name, attachedEntity, dataType, dataPtr, func) \
	(StaticAssertExpr(sizeof(dataType) < COROUTINE_DATA_SIZE), \
	Coroutine_Start_INTERNAL(name, attachedEntity, dataPtr, sizeof(dataType), func))
u64 Coroutine_Start_INTERNAL(String name, EntityHandle attachedEntity, void* dataPtr, u64 dataSize, CoroutineFunction func);

void Coroutine_UpdateAll();

Coroutine* Coroutine_GetById(u64 id);
bool Coroutine_Exists(u64 id);