#pragma once
#include <Common.h>
#include <Platform.h>
#include "AI.h"
#include <glm.hpp>
#include <gtc/quaternion.hpp>

#define MAX_ENTITIES 1024
#define MAX_PREFAB_ENTITIES 256
#define ENTITY_NIL_ID 0
#define PREFAB_NIL_ID BIT(31)

enum EntityType // TODO(yarik): Convert into X() enum
{
	EntityType_Nil,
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

struct Entity
{
	EntityType Type;
	EntityId Id;
	String Name;
	bool Enabled;
	
	EntityFlags Flags;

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
	bool ControllingSomeone; // NOTE(yarik): Player infested someone and controls them
	bool Alive;

	EntityId Parent;
	EntityId FirstChild;
	EntityId NextSibling;
	EntityId PrevSibling;
};

struct Entities
{
	EntityId FirstTopLevelEntity;
	u32 EntitiesCount;
	EntityId NextFreeSlot;
	Entity* Entities;
	bool* UsedEntities;
	
	// WISDOM(nashik): Deletion of prefab entities is not allowed (at least for now) as they are unlikely to be created and destroyed in a loop.
	//	  			   So the PrefabEntities array is dence and the next free slot is always PrefabEntityCount;
	//
	// 				   Prefab IDs have their last bit set to 1 to catch the cases where they are dereferenced as normal entities and vice versa.  
	u32 PrefabEntityCount;
	Entity* PrefabEntities;
};

void Entities_Init(GameMemory* gameMemory);

Entity* Prefab_Add(EntityType type, EntityId parentId = PREFAB_NIL_ID); // NOTE(nashik): Parent can be any entity from a prefab tree
Entity* Prefab_Instantiate(EntityId prefabId);
Entity* Prefab_Get(EntityId prefabId);

Entity* Entity_CreateDetached(EntityType type);
Entity* Entity_Add(EntityType type, EntityId parent = 0);
void Entity_Remove(EntityId id);
void Entity_SetParent(EntityId entityId, EntityId parentId);
Entity* Entity_Get(EntityId id);
Entity* Entity_Get(String name);

glm::mat4x4 Entity_GetLocalTransform(EntityId id);
glm::mat4x4 Entity_GetWorldTransform(EntityId id);
void Entity_SetWorldTransform(EntityId id, glm::mat4x4* worldTransform);
Transform Entity_GetWorldPose(EntityId id); // NOTE(nashik): "pose" here means world position, world rotation and uniform scale
void Entity_SetWorldPose(EntityId id, Transform worldPose);