#include "Entity.h"

#include <gtx/matrix_decompose.hpp>

#define ENTITY_VALID(entityPtr) ((entityPtr)->Type != EntityType_Nil)

extern GameMemory _gameMemory;

void Entities_Init(GameMemory* gameMemory)
{
	Entities* entities = (Entities*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(Entities));
	*entities = Entities{};

	gameMemory->Entities = entities;

	entities->Entities = (Entity*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(Entity) * MAX_ENTITIES);
	entities->NextFreeIndex = 1;
	entities->Root = Entity_CreateDetached(EntityType_Root)->Handle;
	entities->FurthermostEntityIndex = ENTITY_IDX(entities->Root);

	entities->PrefabEntities = (Entity*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(Entity) * MAX_PREFAB_ENTITIES);
	Prefab_Add(EntityType_Nil);
}

#pragma region Prefabs

Entity* Prefab_Add(EntityType type, EntityHandle parentId)
{
	Entities* entities = (Entities*)_gameMemory.Entities;
	Assert(entities->PrefabEntityCount < MAX_PREFAB_ENTITIES && "Used all prefab entity slots!");

	Entity* entity = &entities->PrefabEntities[entities->PrefabEntityCount];
	*entity = {};
	entity->Handle = entities->PrefabEntityCount | BIT(31);
	entity->Type = type;
	entity->Transform.Position = glm::vec3(0);
	entity->Transform.Rotation = glm::quat(1, 0, 0, 0);
	entity->Transform.Scale = glm::vec3(1.0f, 1.0f, 1.0f);
	entity->Parent = PREFAB_NIL_HANDLE;
	entity->FirstChild = PREFAB_NIL_HANDLE;
	entity->NextSibling = PREFAB_NIL_HANDLE;
	entity->PrevSibling = PREFAB_NIL_HANDLE;
	entity->Flags = EntityFlags_Prefab;

	entities->PrefabEntityCount++;

	if (parentId == PREFAB_NIL_HANDLE) return entity;

	Assert(HAS_BIT(parentId, 31) && "Invalid parent Id!");
	Entity* parent = Prefab_Get(parentId);
	entity->Parent = parent->Handle;
	
	if (parent->FirstChild == PREFAB_NIL_HANDLE)
	{
		parent->FirstChild = entity->Handle;
	}
	else
	{
		Entity* lastSibling = Prefab_Get(parent->FirstChild);
		while (lastSibling->NextSibling != PREFAB_NIL_HANDLE)
		{
			lastSibling = Prefab_Get(lastSibling->NextSibling);
		}
		lastSibling->NextSibling = entity->Handle;
		entity->PrevSibling = lastSibling->Handle;
	}

	return entity;
}

Entity* Prefab_Instantiate(EntityHandle prefabId, EntityHandle parentEntityId, EntityHandle prevSiblingEntityId)
{
	if (prefabId == PREFAB_NIL_HANDLE || prefabId == 0) return Entity_Get(ENTITY_NIL_HANDLE);
	
	Entity* prefab = Prefab_Get(prefabId);
	Entity* entity = Entity_CreateDetached(prefab->Type);

	Entity entityCopy = *entity;
	*entity = *prefab;
	entity->Handle = entityCopy.Handle;
	entity->Enabled = true;
	entity->Flags = (EntityFlags)((entity->Flags | EntityFlags_PrefabInstance) & ~EntityFlags_Prefab);

	// FIXME(nashik): AI, Physics and other fields that rely on external systems will be broken in prefab instances.

	entity->Parent = parentEntityId;
	entity->PrevSibling = prevSiblingEntityId;
	entity->FirstChild = Prefab_Instantiate(prefab->FirstChild, entity->Handle, ENTITY_NIL_HANDLE)->Handle;
	entity->NextSibling = Prefab_Instantiate(prefab->NextSibling, entity->Parent, entity->Handle)->Handle;

	return entity;
}

Entity* Prefab_Instantiate(EntityHandle prefabId)
{
	Entity* entity = Prefab_Instantiate(prefabId, ENTITY_NIL_HANDLE, ENTITY_NIL_HANDLE);
	Entity_SetParent(entity->Handle, 0);
	return entity;
}

Entity* Prefab_Get(EntityHandle prefabId)
{
	Assert(HAS_BIT(prefabId, 31) && "Invalid prefab id!");

	Entities* entities = (Entities*)_gameMemory.Entities;

	u32 index = prefabId & (~BIT(31));
	Assert(index >= 0 && index < entities->PrefabEntityCount);

	return &entities->PrefabEntities[index];
}

u32 Prefab_CountEntities(EntityHandle prefabHandle)
{
	Entity* prefab = Prefab_Get(prefabHandle);
	if (prefab->Handle == PREFAB_NIL_HANDLE)
	{
		return 0;
	}
	else
	{
		return 1
			+ Prefab_CountEntities(prefab->FirstChild)
			+ Prefab_CountEntities(prefab->NextSibling);
	}
}

PrefabIterator Prefab_Iterator(EntityHandle prefabHandle)
{
	PrefabIterator iterator = PrefabIterator{};
	iterator.CurrentHandle = prefabHandle;
	iterator.Current = Prefab_Get(prefabHandle);
	return iterator;
}

bool Prefab_IteratorNext(PrefabIterator* iterator)
{
	if (iterator->Current->FirstChild == PREFAB_NIL_HANDLE)
	{
		if (iterator->Current->NextSibling != PREFAB_NIL_HANDLE)
		{
			iterator->CurrentHandle = iterator->Current->NextSibling;
			iterator->Current = Prefab_Get(iterator->CurrentHandle);
			return true;
		}

		Entity* parent = Prefab_Get(iterator->Current->Parent);
		while (parent->Handle != PREFAB_NIL_HANDLE)
		{
			if (parent->NextSibling != PREFAB_NIL_HANDLE)
			{
				iterator->CurrentHandle = parent->NextSibling;
				iterator->Current = Prefab_Get(iterator->CurrentHandle);
				return true;
			}
			parent = Prefab_Get(parent->Parent);
		}
		return false;
	}
	else
	{
		iterator->CurrentHandle = iterator->Current->FirstChild;
		iterator->Current = Prefab_Get(iterator->CurrentHandle);
		return true;
	}
}

#pragma endregion

#pragma region Entities

Entity* Entity_CreateDetached(EntityType type)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	Entity* entity = &entities->Entities[entities->NextFreeIndex];
	
	EntityHandle handle = ENTITY_NIL_HANDLE;
	ENTITY_SET_IDX(handle, entities->NextFreeIndex);
	ENTITY_SET_GEN(handle, ENTITY_GEN(entity->Handle) + 1); // NOTE(yarik): All entities start with generation 1, because it is incremented here. Should be fixed?

	*entity = {};
	
	entity->Handle = handle;
	entity->Type = type;
	entity->Enabled = true;
	entity->Transform.Position = glm::vec3(0);
	entity->Transform.Rotation = glm::quat(1, 0, 0, 0);
	entity->Transform.Scale = glm::vec3(1.0f, 1.0f, 1.0f);

	entities->EntitiesCount++;

	do
	{
		entities->NextFreeIndex++;
	}
	while (ENTITY_VALID(&entities->Entities[entities->NextFreeIndex]));

	if (ENTITY_IDX(entity->Handle) > entities->FurthermostEntityIndex)
	{
		entities->FurthermostEntityIndex = ENTITY_IDX(entity->Handle);
	}

	return entity;
}

Entity* Entity_Add(EntityType type, EntityHandle parent)
{
	Entity* entity = Entity_CreateDetached(type);
	
	if (!ENTITY_VALID(Entity_Get(parent)))
	{
		Entities* entities = (Entities*)_gameMemory.Entities;
		parent = entities->Root;
	}
	Entity_SetParent(entity->Handle, parent);

	return entity;
}

void Entity_Remove(EntityHandle handle)
{
	Assert(!ENTITY_PREFAB(handle) && "Prefab delition is not supported");
	
	Entities* entities = (Entities*)_gameMemory.Entities;

	Entity* entity = Entity_Get(handle);
	if (!ENTITY_VALID(entity) || entity->Handle == entities->Root)
	{
		return;
	}

	// Clear dependencies & remove children if any
	{
		EntityHandle prev = entity->PrevSibling;
		EntityHandle next = entity->NextSibling;

		Entity_Get(prev)->NextSibling = next;
		Entity_Get(next)->PrevSibling = prev;

		Entity* parent = Entity_Get(entity->Parent);
		if (parent->FirstChild == entity->Handle)
		{
			parent->FirstChild = next;
		}

		// NOTE(yarik): Remove entity's chilren
		if (ENTITY_VALID(Entity_Get(entity->FirstChild)))
		{
			Assert(Entity_Get(entity->FirstChild)->Parent == entity->Handle && "Invariant failed. Entity's first child's parent != entity");

			// TODO(yarik): Make some kind of backward Hierarchical EntityIterator from it?

			// NOTE(yarik): Needed for any entity down the tree to move on to a [previous sibling/parent]
			//				when it is done with it's children, so it won't enter an endless loop
			bool popped = false;
			bool removeCurrent = false;

			EntityHandle next = entity->FirstChild;
			while (next != entity->Handle)
			{
				Entity* currentEntity = Entity_Get(next);

				if (ENTITY_VALID(Entity_Get(currentEntity->NextSibling)))
				{
					popped = false;
					removeCurrent = false;
					next = currentEntity->NextSibling;
				}
				else if (ENTITY_VALID(Entity_Get(currentEntity->FirstChild)) && !popped)
				{
					popped = false;
					removeCurrent = false;
					next = currentEntity->FirstChild;
				}
				else if (ENTITY_VALID(Entity_Get(currentEntity->PrevSibling)))
				{
					popped = false;
					removeCurrent = true; // NOTE(yarik): Current entity has no more [siblings after it/children], so it can be removed
					next = currentEntity->PrevSibling;
				}
				else if (ENTITY_VALID(Entity_Get(currentEntity->Parent)))
				{
					popped = true;
					removeCurrent = true; // NOTE(yarik): Current entity has no more [siblings/children], so it can be removed
					next = currentEntity->Parent;
				}
				else
				{
					Assert(false && "Sanity check");
				}

				if (removeCurrent)
				{
					currentEntity->Type = EntityType_Nil;
					entities->EntitiesCount--;

					removeCurrent = false;
					
					if (entities->NextFreeIndex > ENTITY_IDX(currentEntity->Handle))
					{
						entities->NextFreeIndex = ENTITY_IDX(currentEntity->Handle);
					}
				}
			}
		}
	}

	// NOTE(yarik): Remove ourselves
	entity->Type = EntityType_Nil;
	entities->EntitiesCount--;

	if (entities->NextFreeIndex > ENTITY_IDX(entity->Handle))
	{
		entities->NextFreeIndex = ENTITY_IDX(entity->Handle);
	}

	// NOTE(yarik): If some entity previously removed had FurthermostEntityIndex, find new entity with furthermost index
	if (!ENTITY_VALID(&entities->Entities[entities->FurthermostEntityIndex]))
	{
		u32 oldFurthermostEntityIndex = entities->FurthermostEntityIndex;
		for (i64 idx = entities->FurthermostEntityIndex - 1; idx > 0; idx--)
		{
			if (ENTITY_VALID(&entities->Entities[idx]))
			{
				entities->FurthermostEntityIndex = idx;
				break;
			}
		}

		Assert(entities->FurthermostEntityIndex != oldFurthermostEntityIndex
			&& "Couldn't find any valid entity prior to old FurthermostEntityIndex. Even Root entity is absent");
	}
}

void Entity_SetParent(EntityHandle entityHandle, EntityHandle parentHandle)
{
	// TODO(yarik): Preserve World transform
	
	Entities* entities = (Entities*)_gameMemory.Entities;

	Entity* entity = Entity_Get(entityHandle);
	if (!ENTITY_VALID(entity) || entity->Handle == entities->Root)
	{
		return;
	}

	Entity* parent = Entity_Get(parentHandle);
	if (!ENTITY_VALID(parent))
	{
		parent = Entity_Get(entities->Root);
		parentHandle = parent->Handle;
	}
	
	EntityHandle oldParentHandle = entity->Parent;
	entity->Parent = parent->Handle;

	// NOTE(yarik): Clear old references
	EntityHandle prev = entity->PrevSibling;
	EntityHandle next = entity->NextSibling;
	{
		Entity_Get(prev)->NextSibling = next;
		Entity_Get(next)->PrevSibling = prev;

		entity->PrevSibling = ENTITY_NIL_HANDLE;
		entity->NextSibling = ENTITY_NIL_HANDLE;

		Entity* oldParent = Entity_Get(oldParentHandle);
		if (oldParent->FirstChild == entityHandle)
		{
			oldParent->FirstChild = next;
		}
	}

	// NOTE(yarik): Resolve new references
	Entity* lastChild = Entity_Get(parent->FirstChild);
	if (ENTITY_VALID(lastChild))
	{
		while (ENTITY_VALID(Entity_Get(lastChild->NextSibling)))
		{
			lastChild = Entity_Get(lastChild->NextSibling);
		}

		lastChild->NextSibling = entityHandle;
		entity->PrevSibling = lastChild->Handle;
	}
	else
	{
		parent->FirstChild = entityHandle;
	}
}

Entity* Entity_Get(EntityHandle handle)
{
	Entities* entities = (Entities*)_gameMemory.Entities;
	if (ENTITY_PREFAB(handle))
	{
		// NOTE(yarik): Slightly impacts performs [~500ns -> ~3300ns over 100 iterations]
		entities->Entities[0] = Entity{};
		return &entities->Entities[0];
	}

	Entity* entity = &entities->Entities[ENTITY_IDX(handle)];

	bool valid = 
		ENTITY_VALID(entity)
		&& handle != ENTITY_NIL_HANDLE
		&& ENTITY_GEN(handle) == ENTITY_GEN(entity->Handle);
	
	if (!valid)
	{
		// NOTE(yarik): Slightly impacts performs [~500ns -> ~3300ns over 100 iterations]
		entities->Entities[0] = Entity{};
		return &entities->Entities[0];
	}

	return entity;
}

Entity* Entity_Get(String name)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* currentEntity = Entity_Get(iterator.Current);
		if (Str_Compare(name, currentEntity->Name) == 0)
		{
			return currentEntity;
		}
	}
	
	return Entity_Get(ENTITY_NIL_HANDLE);
}

EntityIterator Entity_Iterator(EntityIteratorType type, EntityIteratorFlags flags, EntityHandle startingHandle)
{
	Entities* entities = (Entities*)_gameMemory.Entities;
	
	EntityIterator iterator = EntityIterator{};
	iterator.Type = type;
	iterator.Flags = flags;

	if (startingHandle != ENTITY_NIL_HANDLE)
	{
		iterator.StartingHandle = startingHandle;
		Assert(ENTITY_VALID(Entity_Get(startingHandle)) && "Trying to create EntityIterator with INVALID starting handle.");
	}
	else
	{
		if (type == EntityIteratorType_ReversedLinear)
		{
			Entity* furthermostEntity = &entities->Entities[entities->FurthermostEntityIndex];
			iterator.StartingHandle = furthermostEntity->Handle;
			Assert(ENTITY_VALID(furthermostEntity));
		}
		else
		{
			iterator.StartingHandle = entities->Root;
		}
	}

	iterator.Current = iterator.StartingHandle;

	return iterator;
}

// NOTE(yarik): By default, skips StartingEntity. Use EntityIteratorFlags_DoNotSkipStartingEntity flag to process StartingEntity
bool Entity_IteratorNext(EntityIterator* iterator)
{
	if (iterator->Current == iterator->StartingHandle)
	{
		if (iterator->Type == EntityIteratorType_Hierarchical)
		{
			if (HAS_FLAG(iterator->Flags, EntityIteratorFlags_Hierarchical_SkipDisabled)
				&& !Entity_Get(iterator->Current)->Enabled)
			{
				// NOTE(yarik): Immediately stop iterating, if we are skipping disabled entities
				//				and StartingEntity is disabled
				return false;
			}
		}

		if (HAS_FLAG(iterator->Flags, EntityIteratorFlags_DoNotSkipStartingEntity)
			&& !iterator->ProcessedStartingEntity)
		{
			iterator->ProcessedStartingEntity = true;
			return true;
		}
	}
	
	Entities* entities = (Entities*)_gameMemory.Entities;

	switch (iterator->Type)
	{
		case EntityIteratorType_Linear:
		{
			u64 nextIndex = ENTITY_IDX(iterator->Current) + 1;
			Entity* nextEntity;
			do
			{
				if (nextIndex > entities->FurthermostEntityIndex)
				{
					// No more entities ahead
					return false;
				}

				nextEntity = &entities->Entities[nextIndex++];
			}
			while (!ENTITY_VALID(nextEntity)); // Skip invalid Entities in sparse Entity array

			iterator->Current = nextEntity->Handle;
		} break;
		
		case EntityIteratorType_Hierarchical:
		{
EntityIterator_Hierarchical_SkipProcessedParent:
			
			bool skipCurrentEntity = false;
EntityIterator_Hierarchical_SkipDisabledEntity:
			
			Entity* currentEntity = Entity_Get(iterator->Current);

			if (ENTITY_VALID(Entity_Get(currentEntity->FirstChild))
				&& !iterator->Hierarchical.Popped
				&& !skipCurrentEntity)
			{
				iterator->Current = currentEntity->FirstChild;
			}
			else if (ENTITY_VALID(Entity_Get(currentEntity->NextSibling)))
			{
				iterator->Hierarchical.Popped = false;
				iterator->Current = currentEntity->NextSibling;
			}
			else if (ENTITY_VALID(Entity_Get(currentEntity->Parent))) // Pop to Parent
			{
				iterator->Hierarchical.Popped = true;
				iterator->Current = currentEntity->Parent;
			}
			else
			{
				if (ENTITY_VALID(Entity_Get(iterator->Current)))
				{
					// NOTE(yarik): I believe this case can only happen when the Current Entity is Root
					//				and there are no other entities left.
					return false;
				}
				else
				{
					// NOTE(yarik): I'm not sure whether such case could ever happen,
					//				but if it does, most likely that the Current Entity has been deleted,
					//				while we were iterating over it.
					Assert(false && "Sanity check");
				}
			}

			if (iterator->Hierarchical.Popped)
			{
				if (iterator->Current == iterator->StartingHandle) // Iterator finished
				{
					return false;
				}
				else
				{
					goto EntityIterator_Hierarchical_SkipProcessedParent;
				}
			}

			if (HAS_FLAG(iterator->Flags, EntityIteratorFlags_Hierarchical_SkipDisabled)
				&& !Entity_Get(iterator->Current)->Enabled)
			{
				// NOTE(yarik): Here iterator->Current is a new Entity, selected in the preceding IFs
				skipCurrentEntity = true;
				goto EntityIterator_Hierarchical_SkipDisabledEntity;
			}
		} break;
		
		case EntityIteratorType_ReversedLinear:
		{
			// TODO(yarik): Implement
		} break;
	}

	return true;
}

#pragma endregion

#pragma region Transforms

glm::mat4x4 Entity_GetLocalTransform(EntityHandle id)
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

glm::mat4x4 Entity_GetWorldTransform(EntityHandle id)
{
	Entities* entities = (Entities*)_gameMemory.Entities;

	bool isPrefab = HAS_BIT(id, 31);
	EntityHandle nil = isPrefab ? PREFAB_NIL_HANDLE : ENTITY_NIL_HANDLE;
	Entity* (*entityReferenceFunction)(EntityHandle);
	entityReferenceFunction = isPrefab ? Prefab_Get : (Entity* (*)(EntityHandle))Entity_Get;

	Entity* entity = entityReferenceFunction(id);

	glm::vec3 entityScale = id == nil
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

	Entity* parent = entityReferenceFunction(entity->Parent);
	while (parent->Handle != nil)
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

		parent = entityReferenceFunction(parent->Parent);
	}

	return worldTRS;
}

void Entity_SetWorldTransform(EntityHandle id, glm::mat4x4* worldTransform)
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

Transform Entity_GetWorldPose(EntityHandle id)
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

void Entity_SetWorldPose(EntityHandle id, Transform worldPose)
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

	entity->WorldTRS = Entity_GetWorldTransform(entity->Handle);
}

glm::mat4x4 Transform_ToTRSMatrix(Transform* transform)
{
	glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), transform->Position);
	glm::mat4x4 rotation = glm::mat4_cast(transform->Rotation);
	glm::mat4x4 scale = glm::mat4x4
	{
		transform->Scale.x, 0.0f, 0.0f, 0.0f,
		0.0f, transform->Scale.y, 0.0f, 0.0f,
		0.0f, 0.0f, transform->Scale.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	return translation * rotation * scale;
}

#pragma endregion

String EntityType_ToString(EntityType type)
{
	char* entityTypeZ;
	switch (type)
	{
		case EntityType_Nil:
			entityTypeZ = "EntityType_Nil";
			break;
		case EntityType_Root:
			entityTypeZ = "EntityType_Root";
			break;
		case EntityType_Player:
			entityTypeZ = "EntityType_Player";
			break;
		case EntityType_Target:
			entityTypeZ = "EntityType_Target";
			break;
		case EntityType_Geometry:
			entityTypeZ = "EntityType_Geometry";
			break;
		case EntityType_Scientist:
			entityTypeZ = "EntityType_Scientist";
			break;
		default:
			entityTypeZ = "EntityType_CASE NOT IMPLEMENTED";
			Assert(false && "Case for that EntityType isn't implemented");
			break;
	}
	return Str_FromCStr(entityTypeZ);
}