#pragma once
#include <Common.h>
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
};

void Entity_Init();
Entity* Entity_Create(EntityType type);
void Entity_Remove(EntityId id);
void Entity_SetParent(EntityId entityId, EntityId parentId);
Entity* Entity_Get(EntityId id);
glm::mat4x4 Entity_GetLocalTransform(EntityId id);
glm::mat4x4 Entity_GetGlobalTransform(EntityId id);
void Entity_SetGlobalTransform(EntityId id, glm::mat4x4* globalTransform);