#pragma once
#include <Common.h>
#include <Platform.h>
#include "AI.h"
#include <glm.hpp>
#include <gtc/quaternion.hpp>

#define MAX_ENTITIES 1024

enum EntityType // TODO(yarik): Convert into X() enum
{
	EntityType_Nil,
	EntityType_Player,
	EntityType_Target,
	EntityType_Geometry,
	EntityType_Scientist,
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

	bool ControllingSomeone; // NOTE(yarik): Player infested someone and controls it
	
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
	Entity* Entities;	// 0 - Nil value
	bool* UsedEntities;
	
	u32 PrefabEntityCount;
	Entity* PrefabEntities;	// 0 - Nil value
};

void Entities_Init(GameMemory* gameMemory);

Entity* Prefab_Create(EntityType type);
Entity* Prefab_AddChild(EntityType type, EntityId parentId); // NOTE(nashik): parent can be any entity from a prefab tree
Entity* Prefab_Instantiate(EntityId prefabId);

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