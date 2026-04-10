#include "Entity.h"

#include <gtx/matrix_decompose.hpp>

#define ID_VALID(id) (id > 0 && id < MAX_ENTITIES)

extern GameMemory _gameMemory;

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
}

#pragma region Prefabs

Entity* Prefab_Add(EntityType type, EntityId parentId)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	Entity* entity = &entities->PrefabEntities[entities->PrefabEntityCount];
	*entity = {};
	entity->Id = entities->PrefabEntityCount | BIT(31);
	entity->Type = type;
	entity->Transform.Position = glm::vec3(0);
	entity->Transform.Rotation = glm::quat(1, 0, 0, 0);
	entity->Transform.Scale = glm::vec3(1.0f, 1.0f, 1.0f);
	entity->Parent = PREFAB_NIL_ID;
	entity->FirstChild = PREFAB_NIL_ID;
	entity->NextSibling = PREFAB_NIL_ID;
	entity->PrevSibling = PREFAB_NIL_ID;
	entity->Flags = EntityFlags_Prefab;

	entities->PrefabEntityCount++;

	if (parentId == PREFAB_NIL_ID) return entity;

	Assert(HAS_BIT(parentId, 31) && "Invalid parent Id!");
	Entity* parent = Prefab_Get(parentId);
	entity->Parent = parent->Id;
	Prefab_Get(parent->FirstChild)->PrevSibling = entity->Id;
	entity->NextSibling = parent->FirstChild;
	parent->FirstChild = entity->Id;

	return entity;
}

Entity* Prefab_Instantiate(EntityId prefabId, EntityId parentEntityId, EntityId prevSiblingEntityId)
{
	Entity* prefab = Prefab_Get(prefabId);
	if (prefabId == PREFAB_NIL_ID || prefabId == 0) return Entity_Get(ENTITY_NIL_ID);

	Entity* entity = Entity_Add(prefab->Type);

	Entity entityCopy = *entity;
	*entity = *prefab;
	entity->Id = entityCopy.Id;
	entity->Flags = (EntityFlags)((entity->Flags | EntityFlags_PrefabInstance) & ~EntityFlags_Prefab);

	// FIXME(nashik): AI, Physics and other fields that rely on external systems will be broken in prefab instances.

	entity->Parent = parentEntityId;
	entity->FirstChild = Prefab_Instantiate(prefab->FirstChild, entity->Id, ENTITY_NIL_ID)->Id;
	entity->PrevSibling = prevSiblingEntityId;
	entity->NextSibling = Prefab_Instantiate(prefab->NextSibling, entity->Parent, entity->Id)->Id;

	return entity;
}

Entity* Prefab_Instantiate(EntityId prefabId)
{
	return Prefab_Instantiate(prefabId, ENTITY_NIL_ID, ENTITY_NIL_ID);
}

Entity* Prefab_Get(EntityId prefabId)
{
	if (prefabId == 0) return Prefab_Get(PREFAB_NIL_ID); // NOTE(nashik): a special case to restore ZII
	
	Assert(HAS_BIT(prefabId, 31) && "Invalid prefab id!");

	Entities* entities = (Entities*)_gameMemory.Entities;

	u32 index = prefabId & (~31);
	Assert(index >= 0 && index < entities->PrefabEntityCount);

	return &entities->PrefabEntities[prefabId];
}

#pragma endregion

#pragma region Entities

Entity* Entity_Add(EntityType type, EntityId parent)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	Entity* entity = &entities->Entities[entities->NextFreeSlot];
	*entity = {};
	entity->Id = entities->NextFreeSlot;
	entity->Type = type;
	entity->Enabled = true;
	entity->Transform.Position = glm::vec3(0);
	entity->Transform.Rotation = glm::quat(1, 0, 0, 0);
	entity->Transform.Scale = glm::vec3(1.0f, 1.0f, 1.0f);
	
	entities->EntitiesCount++;
	entities->UsedEntities[entities->NextFreeSlot] = true;

	Entity_SetParent(entity->Id, parent);

	do
	{
		entities->NextFreeSlot++;
	} while (entities->UsedEntities[entities->NextFreeSlot]);

	return entity;
}

void Entity_Remove(EntityId id)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	if (!ID_VALID(id)) return;
	
	entities->EntitiesCount -= entities->UsedEntities[id];
	entities->UsedEntities[id] = false;

	{
		EntityId prev = entities->Entities[id].PrevSibling;
		EntityId next = entities->Entities[id].NextSibling;

		entities->Entities[prev].NextSibling = next;
		entities->Entities[next].PrevSibling = prev;
			
		EntityId parentId = entities->Entities[id].Parent;
		if (entities->Entities[parentId].FirstChild == id)
		{
			entities->Entities[parentId].FirstChild = next;
		}

		// NOTE(yarik): Remove entity's chilren
		if (ID_VALID(entities->Entities[id].FirstChild))
		{
			// NOTE(yarik): Needed for any parent down the tree to move on to a next sibling
			//				when it is done with it's children, so it won't enter an endless loop
			bool popped = false;

			EntityId next = entities->Entities[id].FirstChild;
			while (next != id)
			{
				entities->EntitiesCount -= entities->UsedEntities[next];
				entities->UsedEntities[next] = false;

				if (entities->NextFreeSlot > next)
				{
					entities->NextFreeSlot = next;
				}

				if (ID_VALID(entities->Entities[next].FirstChild) && !popped)
				{
					next = entities->Entities[next].FirstChild;
				}
				else if (ID_VALID(entities->Entities[next].NextSibling))
				{
					popped = false;
					next = entities->Entities[next].NextSibling;
				}
				else /* NOTE(yarik): Pop to World->Entities[next].Parent */
				{
					popped = true;
					next = entities->Entities[next].Parent;
				}
			}
		}

		if (id == entities->FirstTopLevelEntity)
		{
			entities->FirstTopLevelEntity = prev == 0 ? next : prev;
		}
	}

	if (entities->NextFreeSlot > id)
	{
		entities->NextFreeSlot = id;
	}
}

void Entity_SetParent(EntityId entityId, EntityId parentId)
{
	// TODO(yarik): Preserve World transform

	Entities* entities = (Entities*)_gameMemory.Entities;

	if (ID_VALID(entityId) && entities->UsedEntities[entityId])
	{
		Entity* entity = &entities->Entities[entityId];
		EntityId oldParentId = entity->Parent;
		entity->Parent = parentId;

		// NOTE(yarik): Clear old references
		EntityId prev = entity->PrevSibling;
		EntityId next = entity->NextSibling;
		{
			entities->Entities[prev].NextSibling = next;
			entities->Entities[next].PrevSibling = prev;

			entity->PrevSibling = 0;
			entity->NextSibling = 0;

			if (entities->Entities[oldParentId].FirstChild == entityId)
			{
				entities->Entities[oldParentId].FirstChild = next;
			}
		}

		// NOTE(yarik): Resolve new references
		if (ID_VALID(parentId) && entities->UsedEntities[parentId])
		{
			Entity* parent = &entities->Entities[parentId];
			if (ID_VALID(parent->FirstChild) && entities->UsedEntities[parent->FirstChild])
			{
				Entity* lastChild = &entities->Entities[parent->FirstChild];
				while (ID_VALID(lastChild->NextSibling) && entities->UsedEntities[lastChild->NextSibling])
				{
					lastChild = &entities->Entities[lastChild->NextSibling];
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
			if (ID_VALID(entities->FirstTopLevelEntity) && entities->UsedEntities[entities->FirstTopLevelEntity])
			{
				Entity* lastTopLevelEntity;
				if (entity->Id == entities->FirstTopLevelEntity)
				{
					// NOTE(yarik): Handles special case where entity is FirstTopLevelEntity
					//				and it's references to siblings have been set to zeros
					lastTopLevelEntity = &entities->Entities[next];
					entities->FirstTopLevelEntity = next;
				}
				else
				{
					lastTopLevelEntity = &entities->Entities[entities->FirstTopLevelEntity];
				}

				while (ID_VALID(lastTopLevelEntity->NextSibling) && entities->UsedEntities[lastTopLevelEntity->NextSibling])
				{
					lastTopLevelEntity = &entities->Entities[lastTopLevelEntity->NextSibling];
				}

				lastTopLevelEntity->NextSibling = entity->Id;
				entity->PrevSibling = lastTopLevelEntity->Id;
			}
			else
			{
				entities->FirstTopLevelEntity = entity->Id;
			}
		}
	}
}

Entity* Entity_Get(EntityId id)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	if (ID_VALID(id) && entities->UsedEntities[id])
	{
		return &entities->Entities[id];
	}
	else
	{
		entities->Entities[0] = {};
		return &entities->Entities[0];
	}
}

Entity* Entity_Get(String name)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	u32 index = 1;
	u32 updated = 0;
	while (updated < entities->EntitiesCount)
	{
		Entity* entity = Entity_Get(index);
		if (entities->UsedEntities[index++]) updated++;
		else continue;

		if (!Str_Compare(name, entity->Name)) return entity;
	}
}

#pragma endregion

#pragma region Hierarchy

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
	Entities* entities = (Entities*)_gameMemory.Entities;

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
		ID_VALID(parent->Id) && entities->UsedEntities[parent->Id];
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

#pragma endregion