#pragma once
#include <Common.h>
#include <Platform.h>
#include <glm.hpp>
#include <gtc/quaternion.hpp>

#include "Platform.h"

#define MAX_ENTITIES 1024

enum EntityType
{
	EntityType_Nil,
	EntityType_Geometry,
	EntityType_Player,
};

struct Entity
{
	EntityType Type;

	EntityId Id;

	String Name;

	bool Enabled;
	
	glm::vec3 Position;
	glm::quat Rotation;
	glm::vec3 Scale;

	AssetId ModelId;

	u64 MaterialsCount;
	AssetId MaterialsIds[MAX_MESHES_PER_MODEL];

	void* Rigidbody;

	EntityId Parent;
	EntityId FirstChild;
	EntityId NextSibling;
	EntityId PrevSibling;
};

struct Entities
{
	u32 EntitiesCount;
	EntityId NextFreeSlot;
	EntityId FirstTopLevelEntity;
	Entity Entities[MAX_ENTITIES]; // 0 - Nil value
	bool UsedEntities[MAX_ENTITIES];
};

void Entities_Init(GameMemory* gameMemory);
Entity* Entity_Add(EntityType type, EntityId parent = 0);
void Entity_Remove(EntityId id);
void Entity_SetParent(EntityId entityId, EntityId parentId);
Entity* Entity_Get(EntityId id);
glm::mat4x4 Entity_GetLocalTransform(EntityId id);
glm::mat4x4 Entity_GetWorldTransform(EntityId id);
void Entity_SetWorldlTransform(EntityId id, glm::mat4x4* globalTransform);