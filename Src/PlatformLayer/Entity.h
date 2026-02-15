#pragma once
#include <Common.h>
#include <glm.hpp>
#include <gtc/quaternion.hpp>

#define MAX_ENTITIES 1024

enum EntityType
{
	EntityType_Nil
};

struct Entity
{
	EntityId Id;
	
	EntityType Type;

	glm::vec3 Position;
	glm::quat Rotation;
	glm::vec3 Scale;

	ResourceId ModelId;

	u64 MaterialsCount;
	ResourceId MaterialsIds[MAX_MESHES_PER_MODEL];

	EntityId Parent;
	EntityId FirstChild;
	EntityId NextSibling;
};

void Entity_Init();
Entity* Entity_Create();
void Entity_Remove(EntityId id);
void Entity_SetParent(EntityId entityId, EntityId parentId);
Entity* Entity_Get(EntityId id);
glm::mat4x4 Entity_GetLocalTransform(EntityId id);
glm::mat4x4 Entity_GetGlobalTransform(EntityId id);