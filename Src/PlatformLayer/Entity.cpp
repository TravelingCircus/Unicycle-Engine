#include "Entity.h"

#define ID_VALID(id) id > 0 && id < MAX_ENTITIES

extern GameMemory _gameMemory;

static u64 EntitiesCount = 0;
static u64 NextFreeSlot = 1;
static Entity Entities[MAX_ENTITIES]; // 0 - Nil value
static bool Used[MAX_ENTITIES];

void Entity_Init()
{
	Entities[0] = {};
	Used[0] = true;

	_gameMemory.Entities = Entities;//TODO(nashik): move these arrays to game memory permanent arena
	_gameMemory.UsedEntities = Used;
	_gameMemory.EntityCount = &EntitiesCount;
}

Entity* Entity_Create(EntityType type)
{
	Entity* entity = &Entities[NextFreeSlot];
	*entity = {};
	entity->Id = NextFreeSlot;
	entity->Type = type;
	entity->Enabled = true;
	entity->Scale = glm::vec3(1.0f, 1.0f, 1.0f);
	
	EntitiesCount++;
	Used[NextFreeSlot] = true;

	do
	{
		NextFreeSlot++;
	} while (Used[NextFreeSlot]);

	return entity;
}

void Entity_Remove(EntityId id)
{
	if (ID_VALID(id) && Used[id])
	{
		EntitiesCount--;
		Used[id] = false;

		if (NextFreeSlot > id)
		{
			NextFreeSlot = id;
		}
	}
}

void Entity_SetParent(EntityId entityId, EntityId parentId)
{
	if (ID_VALID(entityId) && Used[entityId])
	{
		Entity* entity = Entity_Get(entityId);
		entity->Parent = parentId;

		if (ID_VALID(parentId) && Used[parentId])
		{
			Entity* parent = Entity_Get(parentId);
			if (ID_VALID(parent->FirstChild) && Used[parent->FirstChild])
			{
				Entity* lastChild = Entity_Get(parent->FirstChild);
				while (lastChild->NextSibling != 0)
				{
					lastChild = Entity_Get(lastChild->NextSibling);
				}

				lastChild->NextSibling = entityId;
			}
			else
			{
				parent->FirstChild = entityId;
			}
		}
	}
}

Entity* Entity_Get(EntityId id)
{
	if (ID_VALID(id) && Used[id])
	{
		return &Entities[id];
	}
	else
	{
		// TODO(yarik): Assert that NilEntity is 0-ish, to catch invalid writes
		return &Entities[0];
	}
}

glm::mat4x4 Entity_GetLocalTransform(EntityId id)
{
	Entity* entity = Entity_Get(id);

	glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), entity->Position);
	glm::mat4x4 rotation = glm::mat4_cast(entity->Rotation);
	glm::mat4x4 scale = glm::mat4x4
	{
		entity->Scale.x, 0.0f, 0.0f, 0.0f,
		0.0f, entity->Scale.y, 0.0f, 0.0f,
		0.0f, 0.0f, entity->Scale.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	glm::mat4x4 localTRS = translation * rotation * scale;
	return localTRS;
}

glm::mat4x4 Entity_GetGlobalTransform(EntityId id)
{
	Entity* entity = Entity_Get(id);

	glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), entity->Position);
	glm::mat4x4 rotation = glm::mat4_cast(entity->Rotation);
	glm::mat4x4 scale = glm::mat4x4
	{
		entity->Scale.x, 0.0f, 0.0f, 0.0f,
		0.0f, entity->Scale.y, 0.0f, 0.0f,
		0.0f, 0.0f, entity->Scale.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	glm::mat4x4 localTRS = translation * rotation * scale;
	glm::mat4x4 worldTRS = localTRS;

	for(Entity* parent = Entity_Get(entity->Parent);
		ID_VALID(parent->Id) && Used[parent->Id];
		parent = Entity_Get(parent->Parent))
	{
		glm::mat4x4 parentTranslation = glm::translate(glm::mat4(1.0f), parent->Position);
		glm::mat4x4 parentRotation = glm::mat4_cast(parent->Rotation);
		glm::mat4x4 parentScale = glm::mat4x4
		{
			parent->Scale.x, 0.0f, 0.0f, 0.0f,
			0.0f, parent->Scale.y, 0.0f, 0.0f,
			0.0f, 0.0f, parent->Scale.z, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f
		};

		glm::mat4 parentTRS = parentTranslation * parentRotation * parentScale;

		worldTRS = parentTRS * worldTRS;
	}

	return worldTRS;
}

void Entity_SetGlobalTransform(EntityId id, glm::mat4x4* globalTransform)
{
}
