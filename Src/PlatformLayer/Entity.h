#pragma once
#include <Common.h>
#include <glm.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <gtx/quaternion.hpp>

#define MAX_ENTITIES 1024

typedef u64 EntityId;
typedef u64 ResourceId; // TODO(yarik): This is retarded (Can't include ResourceSystem.h). Do something with it 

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