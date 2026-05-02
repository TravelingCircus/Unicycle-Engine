#pragma once

#include <Common.h>
#include <Platform.h>
#include "AI.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

#define MAX_ENTITIES 1024
#define MAX_PREFAB_ENTITIES 256
#define ENTITY_NIL_HANDLE 0
#define PREFAB_NIL_HANDLE BIT(31)

enum EntityType // TODO(yarik): Convert into X() enum
{
	EntityType_Nil,
	EntityType_Root,
	EntityType_Player,
	EntityType_Target,
	EntityType_Geometry,
	EntityType_Scientist,
};

enum EntityFlags
{
	EntityFlags_None = 0,

	EntityFlags_Prefab = BIT(5),
	EntityFlags_PrefabInstance = BIT(6),
};

struct Transform
{
	glm::vec3 Position;
	glm::quat Rotation;
	glm::vec3 Scale;
};

// WISDOM(nashik): EntityHandle bit structure
//				   0  - 23: Index
//				   24 - 29: Generation
//				   30:		[not used]
//				   31:		Prefab Flag

#define ENTITY_IDX(handle) (handle & 0xFFFFFF)
#define ENTITY_GEN(handle) (handle & 0x3F000000)
#define ENTITY_PREFAB(handle) (handle & 0x80000000)

#define ENTITY_SET_IDX(handle, value) handle = ((handle&0xFF000000) | (value&0x00FFFFFF))
#define ENTITY_SET_GEN(handle, value) handle = ((handle&0xC0FFFFFF) | ((value << 23)&0x3F000000))
#define ENTITY_SET_PREFAB(handle, value) handle = ((handle&0x7FFFFFFF) | (value << 31))

#define ENTITY_VERSION 1
struct Entity
{
	EntityType Type;
	EntityHandle Handle;
	String Name;
	bool Enabled;
	
	EntityFlags Flags;

	EntityHandle Parent;
	EntityHandle FirstChild;
	EntityHandle PrevSibling;
	EntityHandle NextSibling;

	Transform Transform;
	glm::mat4x4 WorldTRS;

	AssetId ModelId;
	u64 MaterialsCount;
	AssetId MaterialsIds[MAX_MESHES_PER_MODEL];
	
	void* Rigidbody;

	struct
	{
		bool IsActive;
		BehaviourTree BehaviourTree;

		glm::vec3 Waypoints[8];
		u32 CurrentWaypoint;
		u32 WaypointsCount;
	} AI;

	bool Infested; // NOTE(yarik): Controlled by Player
	bool ControllingSomeone; // NOTE(yarik): Player infested someone and controls them.
							 // TODO(yarik): This is global info and should not be here. Move somewhere
	bool Alive;
};

struct Entities
{
	EntityHandle Root;
	u32 EntitiesCount;
	EntityHandle NextFreeIndex;
	Entity* Entities;
	
	// WISDOM(nashik): Deletion of prefab entities is not allowed (at least for now) as they are unlikely to be created and destroyed in a loop.
	//	  			   So the PrefabEntities array is dence and the next free slot is always PrefabEntityCount;
	//
	// 				   Prefab IDs have their last bit set to 1 to catch the cases where they are dereferenced as normal entities and vice versa.  
	u32 PrefabEntityCount;
	Entity* PrefabEntities;
};

struct PrefabIterator
{
	EntityHandle CurrentHandle;
	Entity* Current;
};

void Entities_Init(GameMemory* gameMemory);

Entity* Prefab_Add(EntityType type, EntityHandle parentHandle = PREFAB_NIL_HANDLE); // NOTE(nashik): Parent can be any entity from a prefab tree
Entity* Prefab_Instantiate(EntityHandle prefabHandle);
Entity* Prefab_Get(EntityHandle prefabHandle);
u32 Prefab_CountEntities(EntityHandle prefabHandle);
PrefabIterator Prefab_Iterator(EntityHandle prefabHandle);
bool Prefab_IteratorNext(PrefabIterator* iterator);

Entity* Entity_CreateDetached(EntityType type);
Entity* Entity_Add(EntityType type, EntityHandle parent = 0);
void Entity_Remove(EntityHandle id);
void Entity_SetParent(EntityHandle entityId, EntityHandle parentId);
Entity* Entity_Get(EntityHandle id);
Entity* Entity_Get(String name);

glm::mat4x4 Entity_GetLocalTransform(EntityHandle id);
glm::mat4x4 Entity_GetWorldTransform(EntityHandle id);
void Entity_SetWorldTransform(EntityHandle id, glm::mat4x4* worldTransform);
Transform Entity_GetWorldPose(EntityHandle id); // NOTE(nashik): "pose" here means world position, world rotation and uniform scale
void Entity_SetWorldPose(EntityHandle id, Transform worldPose);

glm::mat4x4 Transform_ToTRSMatrix(Transform* transform);

String EntityType_ToString(EntityType type);