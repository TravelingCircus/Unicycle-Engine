#pragma once

#include <Common.h>
#include <Platform.h>

#include "AI.h"
#include "Physics.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

#define MAX_ENTITIES 2048
#define MAX_PREFAB_ENTITIES 512

void World_Init(GameMemory* gameMemory);

// ====== Transform ======

struct Transform
{
	glm::vec3 Position;
	glm::quat Rotation;
	glm::vec3 Scale;
};

void Entity_UpdateWorldTRSRecursive(EntityHandle handle);
glm::mat4x4 Entity_BuildLocalTRS(EntityHandle id);
glm::mat4x4 Entity_BuildWorldTRS(EntityHandle id);
void Entity_SetWorldTransform(EntityHandle id, glm::mat4x4* worldTransform);
Transform Entity_GetWorldPose(EntityHandle id); // NOTE(nashik): "pose" here means world position, world rotation and uniform scale
void Entity_SetWorldPose(EntityHandle id, Transform worldPose);
glm::mat4x4 Transform_ToTRSMatrix(Transform* transform);

// ====== Components ======

enum EntityComponentFlags
{
	EntityComponent_None	  = 0,
	EntityComponent_Renderer  = BIT(0),
	EntityComponent_Rigidbody = BIT(1),
	EntityComponent_AI        = BIT(2),
};

enum RigidbodyType
{
	RigidbodyType_Static    = 0, //rp3d::BodyType::STATIC,
	RigidbodyType_Kinematic = 1, //rp3d::BodyType::KINEMATIC,
	RigidbodyType_Dynamic   = 2, //rp3d::BodyType::DYNAMIC,
};

enum ColliderType
{
	ColliderType_Invalid = 0,
	ColliderType_Box	 = 1,
	ColliderType_Sphere  = 2,
};

struct Collider
{
	ColliderType Type;

	union
	{
		struct
		{
			// CONSIDER(yarik): Replace with Size and Center
			glm::vec3 Min;
			glm::vec3 Max;
		} Box;

		struct
		{
			glm::vec3 Center;
			f32 Radius;
		} Sphere;
	};
};

// ====== Entity ======

enum EntityType // TODO(yarik): Convert into X() enum
{
	EntityType_Nil,
	EntityType_Root,
	EntityType_Player,
	EntityType_Target,
	EntityType_Geometry,
	EntityType_Scientist,
};

String EntityType_ToString(EntityType type);

enum EntityFlags
{
	EntityFlags_None = 0,

	EntityFlags_Prefab = BIT(5),
	EntityFlags_PrefabInstance = BIT(6),
};

// WISDOM(nashik): EntityHandle bit structure
//				   0  - 23: Index
//				   24 - 29: Generation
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

#define ENTITY_VERSION 2
struct Entity
{
	EntityType Type;
	EntityHandle Handle;
	String Name;
	bool Enabled; // TODO(yarik): Move to DATA_FIELDS section
	
	EntityFlags Flags;

	EntityHandle Parent;
	EntityHandle FirstChild;
	EntityHandle PrevSibling;
	EntityHandle NextSibling;

	u8 DATA_FIELDS_START; // NOTE(yarik): Data Fields are copied on Cloning

	Transform Transform;
	glm::mat4x4 WorldTRS;
	glm::vec3 WorldLossyScale;
	
	EntityComponentFlags Components;

	struct
	{
		AssetId ModelId;
		u64 MaterialsCount;
		AssetId MaterialsIds[MAX_MESHES_PER_MODEL];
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

		glm::vec3 Waypoints[8];
		u32 CurrentWaypoint;
		u32 WaypointsCount;
	} AI;

	bool Infested;				// NOTE(yarik): Controlled by Player
	bool ControllingSomeone;	// NOTE(yarik): Player infested someone and controls them.
								// TODO(yarik): This is global info and should not be here. Move somewhere
	bool Alive;

	u8 DATA_FIELDS_END;
};

Entity* Entity_CreateDetached(EntityType type);
void Entity_InitExternalSystems(EntityHandle handle);
void Entity_DisposeExternalSystems(EntityHandle handle);
EntityHandle Entity_Clone(EntityHandle originalHandle);
Entity* Entity_Add(EntityType type, EntityHandle parent = ENTITY_NIL_HANDLE);
void Entity_Remove(EntityHandle id);
void Entity_SetParent(EntityHandle entityId, EntityHandle parentId);
Entity* Entity_Get(EntityHandle id);
Entity* Entity_Get(String name);
void Entity_ForceInsert(Entity* entity);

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

enum EditorMode
{
	EditorMode_Edit,
	EditorMode_Play,
};

struct World
{
	EditorMode EditorMode;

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
};



WorldInfo* World_ListAllWorlds(Arena* arena, u32* outCount);

void World_SubmitCommand(WorldCommand command);
void World_HandleDeferredCommand();

// ====== Prefab ======

Entity* Prefab_Add(EntityType type, EntityHandle parentHandle = PREFAB_NIL_HANDLE); // NOTE(nashik): Parent can be any entity from a prefab tree
Entity* Prefab_Instantiate(EntityHandle prefabHandle);
Entity* Prefab_Get(EntityHandle prefabHandle);

// TODO(yarik): Merge with EntityIterator?
struct PrefabIterator
{
	EntityHandle CurrentHandle;
	Entity* Current;
};

PrefabIterator Prefab_Iterator(EntityHandle prefabHandle);
bool Prefab_IteratorNext(PrefabIterator* iterator);