#include "Entity.h"

#include <gtx/matrix_decompose.hpp>

#define ID_VALID(id) id > 0 && id < MAX_ENTITIES

static Entities* World;

void Entities_Init(GameMemory* gameMemory)
{
	if (!gameMemory->Entities)
	{
		Entities* entities = (Entities*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(Entities));
		*entities = Entities{};
		entities->Entities = (Entity*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(Entity) * MAX_ENTITIES);
		entities->UsedEntities = (bool*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(bool) * MAX_ENTITIES);
		entities->NextFreeSlot = 1;

		gameMemory->Entities = entities;
	}

	World = (Entities*)gameMemory->Entities;
}

Entity* Entity_Add(EntityType type, EntityId parent)
{
	Entity* entity = &World->Entities[World->NextFreeSlot];
	*entity = {};
	entity->Id = World->NextFreeSlot;
	entity->Type = type;
	entity->Enabled = true;
	entity->Transform.Position = glm::vec3(0);
	entity->Transform.Rotation = glm::quat(1, 0, 0, 0);
	entity->Transform.Scale = glm::vec3(1.0f, 1.0f, 1.0f);
	
	World->EntitiesCount++;
	World->UsedEntities[World->NextFreeSlot] = true;

	Entity_SetParent(entity->Id, parent);

	do
	{
		World->NextFreeSlot++;
	} while (World->UsedEntities[World->NextFreeSlot]);

	return entity;
}

void Entity_Remove(EntityId id)
{
	if (ID_VALID(id))
	{
		World->EntitiesCount -= World->UsedEntities[id];
		World->UsedEntities[id] = false;

		{
			EntityId prev = World->Entities[id].PrevSibling;
			EntityId next = World->Entities[id].NextSibling;

			World->Entities[prev].NextSibling = next;
			World->Entities[next].PrevSibling = prev;
			
			EntityId parentId = World->Entities[id].Parent;
			if (World->Entities[parentId].FirstChild == id)
			{
				World->Entities[parentId].FirstChild = next;
			}

			// NOTE(yarik): Remove entity's chilren
			if (ID_VALID(World->Entities[id].FirstChild))
			{
				// NOTE(yarik): Needed for any parent down the tree to move on to a next sibling
				//				when it is done with it's children, so it won't enter an endless loop
				bool popped = false;

				EntityId next = World->Entities[id].FirstChild;
				while (next != id)
				{
					World->EntitiesCount -= World->UsedEntities[next];
					World->UsedEntities[next] = false;

					if (World->NextFreeSlot > next)
					{
						World->NextFreeSlot = next;
					}

					if (ID_VALID(World->Entities[next].FirstChild) && !popped)
					{
						next = World->Entities[next].FirstChild;
					}
					else if (ID_VALID(World->Entities[next].NextSibling))
					{
						popped = false;
						next = World->Entities[next].NextSibling;
					}
					else /* NOTE(yarik): Pop to World->Entities[next].Parent */
					{
						popped = true;
						next = World->Entities[next].Parent;
					}
				}
			}

			if (id == World->FirstTopLevelEntity)
			{
				World->FirstTopLevelEntity = prev == 0 ? next : prev;
			}
		}

		if (World->NextFreeSlot > id)
		{
			World->NextFreeSlot = id;
		}
	}
}

void Entity_SetParent(EntityId entityId, EntityId parentId)
{
	// TODO(yarik): Preserve World transform

	if (ID_VALID(entityId) && World->UsedEntities[entityId])
	{
		Entity* entity = &World->Entities[entityId];
		EntityId oldParentId = entity->Parent;
		entity->Parent = parentId;

		// NOTE(yarik): Clear old references
		EntityId prev = entity->PrevSibling;
		EntityId next = entity->NextSibling;
		{
			World->Entities[prev].NextSibling = next;
			World->Entities[next].PrevSibling = prev;

			entity->PrevSibling = 0;
			entity->NextSibling = 0;

			if (World->Entities[oldParentId].FirstChild == entityId)
			{
				World->Entities[oldParentId].FirstChild = next;
			}
		}

		// NOTE(yarik): Resolve new references
		if (ID_VALID(parentId) && World->UsedEntities[parentId])
		{
			Entity* parent = &World->Entities[parentId];
			if (ID_VALID(parent->FirstChild) && World->UsedEntities[parent->FirstChild])
			{
				Entity* lastChild = &World->Entities[parent->FirstChild];
				while (ID_VALID(lastChild->NextSibling) && World->UsedEntities[lastChild->NextSibling])
				{
					lastChild = &World->Entities[lastChild->NextSibling];
				}

				lastChild->NextSibling = entityId;
				entity->PrevSibling = lastChild->Id;
			}
			else
			{
				parent->FirstChild = entityId;
			}
		}
		// NOTE(yarik): Deal with Top Level Entities if new parent is 0
		else
		{
			if (ID_VALID(World->FirstTopLevelEntity) && World->UsedEntities[World->FirstTopLevelEntity])
			{
				Entity* lastTopLevelEntity;
				if (entity->Id == World->FirstTopLevelEntity)
				{
					// NOTE(yarik): Handles special case where entity is FirstTopLevelEntity
					//				and it's references to siblings have been set to zeros
					lastTopLevelEntity = &World->Entities[next];
					World->FirstTopLevelEntity = next;
				}
				else
				{
					lastTopLevelEntity = &World->Entities[World->FirstTopLevelEntity];
				}

				while (ID_VALID(lastTopLevelEntity->NextSibling) && World->UsedEntities[lastTopLevelEntity->NextSibling])
				{
					lastTopLevelEntity = &World->Entities[lastTopLevelEntity->NextSibling];
				}

				lastTopLevelEntity->NextSibling = entity->Id;
				entity->PrevSibling = lastTopLevelEntity->Id;
			}
			else
			{
				World->FirstTopLevelEntity = entity->Id;
			}
		}
	}
}

Entity* Entity_Get(EntityId id)
{
	if (ID_VALID(id) && World->UsedEntities[id])
	{
		return &World->Entities[id];
	}
	else
	{
		World->Entities[0] = {};
		return &World->Entities[0];
	}
}

Entity* Entity_Get(String name)
{
	u32 index = 1;
	u32 updated = 0;
	while (updated < World->EntitiesCount)
	{
		Entity* entity = Entity_Get(index);
		if (World->UsedEntities[index++]) updated++;
		else continue;

		if (!Str_Compare(name, entity->Name)) return entity;
	}
}

glm::mat4x4 Entity_GetLocalTransform(EntityId id)
{
	Entity* entity = Entity_Get(id);

	glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), entity->Transform.Position);
	glm::mat4x4 rotation = glm::mat4_cast(entity->Transform.Rotation);
	glm::mat4x4 scale = glm::mat4x4
	{
		entity->Transform.Scale.x, 0.0f, 0.0f, 0.0f,
		0.0f, entity->Transform.Scale.y, 0.0f, 0.0f,
		0.0f, 0.0f, entity->Transform.Scale.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	glm::mat4x4 localTRS = translation * rotation * scale;
	return localTRS;
}

glm::mat4x4 Entity_GetWorldTransform(EntityId id)
{
	Entity* entity = Entity_Get(id);

	glm::vec3 entityScale = id == 0
		? glm::vec3(1.0f, 1.0f, 1.0f)
		: entity->Transform.Scale;

	glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), entity->Transform.Position);
	glm::mat4x4 rotation = glm::mat4_cast(entity->Transform.Rotation);
	glm::mat4x4 scale = glm::mat4x4
	{
		entityScale.x, 0.0f, 0.0f, 0.0f,
		0.0f, entityScale.y, 0.0f, 0.0f,
		0.0f, 0.0f, entityScale.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	glm::mat4x4 localTRS = translation * rotation * scale;
	glm::mat4x4 worldTRS = localTRS;

	for(Entity* parent = Entity_Get(entity->Parent);
		ID_VALID(parent->Id) && World->UsedEntities[parent->Id];
		parent = Entity_Get(parent->Parent))
	{
		glm::mat4x4 parentTranslation = glm::translate(glm::mat4(1.0f), parent->Transform.Position);
		glm::mat4x4 parentRotation = glm::mat4_cast(parent->Transform.Rotation);
		glm::mat4x4 parentScale = glm::mat4x4
		{
			parent->Transform.Scale.x, 0.0f, 0.0f, 0.0f,
			0.0f, parent->Transform.Scale.y, 0.0f, 0.0f,
			0.0f, 0.0f, parent->Transform.Scale.z, 0.0f,
			0.0f, 0.0f, 0.0f, 1.0f
		};

		glm::mat4 parentTRS = parentTranslation * parentRotation * parentScale;

		worldTRS = parentTRS * worldTRS;
	}

	return worldTRS;
}

void Entity_SetWorldTransform(EntityId id, glm::mat4x4* worldTransform)
{
	Entity* entity = Entity_Get(id);

	glm::mat4 parentWorld = Entity_GetWorldTransform(entity->Parent);
	Assert(parentWorld[0][0] != 0.0f && parentWorld[1][1] != 0.0f && parentWorld[2][2] != 0.0f);
	glm::mat4 local = glm::inverse(parentWorld) * (*worldTransform);

	glm::vec3 skew;
	glm::vec4 perspective;
	glm::decompose(		// NOTE(nashik): this is probably slow af
		local,
		entity->Transform.Scale,
		entity->Transform.Rotation,
		entity->Transform.Position,
		skew,
		perspective
	);

	entity->WorldTRS = *worldTransform;
}

Transform Entity_GetWorldPose(EntityId id)
{
	glm::mat4 world = Entity_GetWorldTransform(id);

	glm::vec3 pos = glm::vec3(world[3]);

	glm::mat3 basis(world);

	basis[0] = glm::normalize(basis[0]);
	basis[1] = glm::normalize(basis[1]);
	basis[2] = glm::normalize(basis[2]);

	glm::quat rot = glm::normalize(glm::quat_cast(basis));

	return { pos, rot };
}

void Entity_SetWorldPose(EntityId id, Transform worldPose)
{
	Entity* entity = Entity_Get(id);

	// Build world rigid matrix from physics pose
	glm::mat4 world =
		glm::translate(glm::mat4(1.0f), worldPose.Position) *
		glm::mat4_cast(glm::normalize(worldPose.Rotation));

	if (entity->Parent != 0)
	{
		glm::mat4 parentWorld = Entity_GetWorldTransform(entity->Parent);
		glm::mat4 invParent = glm::inverse(parentWorld);

		world = invParent * world;
	}

	// Extract local position directly
	glm::vec3 localPos = glm::vec3(world[3]);

	// Remove scale contamination from rotation
	glm::mat3 basis(world);

	basis[0] = glm::normalize(basis[0]);
	basis[1] = glm::normalize(basis[1]);
	basis[2] = glm::normalize(basis[2]);

	glm::quat localRot = glm::normalize(glm::quat_cast(basis));

	entity->Transform.Position = localPos;
	entity->Transform.Rotation = localRot;

	entity->WorldTRS = Entity_GetWorldTransform(entity->Id);
}