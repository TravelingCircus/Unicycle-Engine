#include "Entity.h"

#include "Serialization.h"
#include "Navigation.h"
#include "Rendering.h"
#include "Assets.h"
#include "BehaviourTree.h"
#include "LLMPlanner.h"

#include <gtx/matrix_decompose.hpp>

#define ENTITY_VALID(entityPtr) ((entityPtr)->Type != EntityType_Nil)

extern GameMemory g_GameMemory;

static void Entity_CopyDataFields(Entity* destination, Entity* source);

void World_Init(GameMemory* gameMemory)
{
	World* world = ALLOC(gameMemory->PermanentArena, World, 1);
	*world = World{};

	gameMemory->World = world;

	world->Entities = ALLOC(gameMemory->PermanentArena, Entity, MAX_ENTITIES);
	world->NextFreeIndex = 1;
	world->Root = Entity_CreateDetached(EntityType_Root, STR("Root"))->Handle;
	world->FurthermostEntityIndex = ENTITY_IDX(world->Root);

	world->ControlCamera = true;
	world->ControlPlayer = true;
	world->ControlAI = false;

	world->PrefabEntities = ALLOC(gameMemory->PermanentArena, Entity, MAX_PREFAB_ENTITIES);
	Prefab_AddEmpty();
}

#pragma region Prefabs

PrefabHandle Prefab_AddEmpty()
{
	World* world = (World*)g_GameMemory.World;
	Assert(world->PrefabEntityCount < MAX_PREFAB_ENTITIES && "Used all prefab entity slots!");

	Entity* prefab = &world->PrefabEntities[world->PrefabEntityCount];
	*prefab = {};
	prefab->Type = EntityType_Nil;
	prefab->Handle = world->PrefabEntityCount | PREFAB_MASK;

	prefab->Flags = EntityFlags_Prefab;
	prefab->Transform.Position = glm::vec3(0);
	prefab->Transform.Rotation = glm::quat(1, 0, 0, 0);
	prefab->Transform.Scale = glm::vec3(1.0f, 1.0f, 1.0f);
	prefab->Parent = PREFAB_NIL_HANDLE;
	prefab->FirstChild = PREFAB_NIL_HANDLE;
	prefab->NextSibling = PREFAB_NIL_HANDLE;
	prefab->PrevSibling = PREFAB_NIL_HANDLE;

	world->PrefabEntityCount++;

	return prefab->Handle;
}

PrefabHandle Prefab_AddIntoHierarchy(AssetId prefabId, PrefabHandle parentHandle)
{
	Entity* prefab = Prefab_Get(Prefab_AddEmpty());
	prefab->PrefabId = prefabId;

	Entity* parent = Prefab_Get(parentHandle);
	if (parent->Handle == PREFAB_NIL_HANDLE)
	{
		Asset* prefabAsset = Assets_GetById(prefabId, AssetType_Prefab);
		parent = Prefab_Get(prefabAsset->Prefab.RootHandle);
	}

	Assert(parent->Handle != PREFAB_NIL_HANDLE && "Sanity Check");
	Assert(HAS_BIT(parent->Handle, PREFAB_BIT) && "Invalid parent Handle!");
	Assert(HAS_FLAGS(parent->Flags, EntityFlags_Prefab) && "Sanity Check");

	prefab->Parent = parent->Handle;

	if (parent->FirstChild == PREFAB_NIL_HANDLE)
	{
		parent->FirstChild = prefab->Handle;
	}
	else
	{
		Entity* lastSibling = Prefab_Get(parent->FirstChild);
		while (lastSibling->NextSibling != PREFAB_NIL_HANDLE)
		{
			lastSibling = Prefab_Get(lastSibling->NextSibling);
		}
		lastSibling->NextSibling = prefab->Handle;
		prefab->PrevSibling = lastSibling->Handle;
	}

	return prefab->Handle;
}

Asset* Prefab_CreateAsset(AssetId id, String name, String dataRelativeFilePath, bool isMutable)
{
	Asset* prefabAsset = Assets_Add(AssetType_Prefab, id, name, dataRelativeFilePath, isMutable);

	prefabAsset->Prefab.RootHandle = Prefab_AddEmpty();
	Prefab_Get(prefabAsset->Prefab.RootHandle)->PrefabId = prefabAsset->Id;

	return prefabAsset;
}

static Entity* Prefab_Instance_FindRoot(EntityHandle entityHandle)
{
	Assert(!ENTITY_PREFAB(entityHandle));

	Entity* entity = Entity_Get(entityHandle);

	bool valid =
		HAS_FLAGS(entity->Flags, EntityFlags_PrefabInstance)
		&& entity->PrefabId != ASSET_NIL_ID;
	if (!valid)
	{
		return ENTITY_NIL_HANDLE;
	}

	Entity* parent = Entity_Get(entity->Parent);
	while (parent->PrefabId == entity->PrefabId)
	{
		entity = parent;
		parent = Entity_Get(entity->Parent);
	}

	return entity;
}

static PrefabHandle Prefab_PackRecursive(EntityHandle entityHandle, AssetId prefabId, PrefabHandle parentPrefab, PrefabHandle prevSiblingPrefab)
{
	Assert(parentPrefab != PREFAB_NIL_HANDLE);
	Assert(HAS_BIT(prevSiblingPrefab, PREFAB_BIT));

	Entity* entity = Entity_Get(entityHandle);
	if (entity->Handle == ENTITY_NIL_HANDLE)
	{
		return PREFAB_NIL_HANDLE;
	}

	Entity* prefab = Prefab_Get(Prefab_AddIntoHierarchy(prefabId, parentPrefab));

	Entity_CopyDataFields(prefab, entity);

	prefab->PrefabId = prefabId;
	prefab->Name = Str_Copy(entity->Name, g_GameMemory.PermanentArena);
	FLAGS_CLEAR(prefab->Flags, EntityFlags_PrefabInstance);
	FLAGS_SET(prefab->Flags, EntityFlags_Prefab);

	prefab->FirstChild = Prefab_PackRecursive(entity->FirstChild, prefabId, prefab->Handle, PREFAB_NIL_HANDLE);
	prefab->PrevSibling = prevSiblingPrefab;
	prefab->NextSibling = Prefab_PackRecursive(entity->NextSibling, prefabId, parentPrefab, prefab->Handle);

	return prefab->Handle;
}

AssetId Prefab_Pack(EntityHandle entityHandle)
{
	Entity* entity = Entity_Get(entityHandle);
	Assert(!HAS_FLAGS(entity->Flags, EntityFlags_PrefabInstance | EntityFlags_Prefab) && "Sanity Check");

	// Create Prefab Asset
	AssetId prefabId = AssetId_Random();
	String prefabName = entity->Name;
	String prefabPath = Str_Format(g_GameMemory.PermanentArena, "Data/" PREFABS_DIR_NAME "/%S.pref", prefabName);
	Asset* prefabAsset = Prefab_CreateAsset(prefabId, prefabName, prefabPath, true);

	// Mark original entity hierarchy as Prefab Instances
	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, EntityIteratorFlags_DoNotSkipStartingEntity, entity->Handle);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* currentEntity = Entity_Get(iterator.Current);
		FLAGS_SET(currentEntity->Flags, EntityFlags_PrefabInstance);
		currentEntity->PrefabId = prefabAsset->Id;
	}

	// Pack original hierarchy into Prefab
	{
		Entity* prefabRoot = Prefab_Get(prefabAsset->Prefab.RootHandle);
		Assert(prefabRoot->Handle != PREFAB_NIL_HANDLE  && "Sanity Check");

		Entity_CopyDataFields(prefabRoot, entity);

		prefabRoot->PrefabId = prefabAsset->Id;
		prefabRoot->Name = Str_Copy(entity->Name, g_GameMemory.PermanentArena);
		FLAGS_CLEAR(prefabRoot->Flags, EntityFlags_PrefabInstance);
		FLAGS_SET(prefabRoot->Flags, EntityFlags_Prefab);

		// Clear root transform, so it will be in the world center
		prefabRoot->Transform.Position = glm::vec3(0);
		prefabRoot->Transform.Rotation = glm::identity<glm::quat>();

		prefabRoot->FirstChild = Prefab_PackRecursive(entity->FirstChild, prefabAsset->Id, prefabRoot->Handle, PREFAB_NIL_HANDLE);
	}

	// Save to file
	if (prefabAsset->FilePath.Size > 0)
	{
		String filePath = Path_DataRelativeToDataStyle(prefabAsset->FilePath, g_GameMemory.FrameArena);
		SerializeToFile(filePath, prefabAsset, g_GameMemory.FrameArena);
	}

	return prefabAsset->Id;
}

AssetId Prefab_Overwrite(EntityHandle entityHandle, AssetId prefabToOverwrite)
{
	Entity* entity = Entity_Get(entityHandle);
	Assert(!HAS_FLAGS(entity->Flags, EntityFlags_Prefab) && "Sanity Check");
	Assert(HAS_FLAGS(entity->Flags, EntityFlags_PrefabInstance) && "Sanity Check");

	Entity* instanceRoot = Prefab_Instance_FindRoot(entity->Handle);
	Assert(instanceRoot->Handle != ENTITY_NIL_HANDLE && "Sanity Check");

	Asset* prefabAsset = Assets_GetById(prefabToOverwrite, AssetType_Prefab);
	Assert(prefabAsset->Handle != ASSET_NIL_HANDLE && "Sanity Check");
	Assert(prefabAsset->IsMutable && "Prefab SHOULD BE MUTABLE in order to be overwritten!");

	// Pack instance hierarchy into Prefab (Currently, doesn't free old prefab hierarchy)
	{
		Entity* prefabRoot = Prefab_Get(prefabAsset->Prefab.RootHandle);
		Assert(prefabRoot->Handle != PREFAB_NIL_HANDLE && "Sanity Check");

		Entity_CopyDataFields(prefabRoot, instanceRoot);

		prefabRoot->PrefabId = prefabAsset->Id;
		prefabRoot->Name = Str_Copy(instanceRoot->Name, g_GameMemory.PermanentArena);
		FLAGS_CLEAR(prefabRoot->Flags, EntityFlags_PrefabInstance);
		FLAGS_SET(prefabRoot->Flags, EntityFlags_Prefab);

		// Clear root transform, so it will be in the world center
		prefabRoot->Transform.Position = glm::vec3(0);
		prefabRoot->Transform.Rotation = glm::identity<glm::quat>();
		prefabRoot->WorldTRS = glm::identity<glm::mat4x4>();
		prefabRoot->WorldLossyScale = glm::vec3(0.0f);

		prefabRoot->FirstChild = Prefab_PackRecursive(instanceRoot->FirstChild, prefabAsset->Id, prefabRoot->Handle, PREFAB_NIL_HANDLE);
	}

#if 0
	// Update instances in scene
	// FIXME(yarik): Currently this is completely broken
	Prefab_UpdateAllInstances(prefabAsset->Id);
#endif

	// Save to file
	if (prefabAsset->FilePath.Size > 0)
	{
		String filePath = Path_DataRelativeToDataStyle(prefabAsset->FilePath, g_GameMemory.FrameArena);
		SerializeToFile(filePath, prefabAsset, g_GameMemory.FrameArena);
	}

	return prefabAsset->Id;
}

Entity* Prefab_Get(PrefabHandle prefabHandle)
{
	Assert(HAS_BIT(prefabHandle, PREFAB_BIT) && "Invalid prefab Handle!");

	World* world = (World*)g_GameMemory.World;

	u32 index = prefabHandle & ~PREFAB_MASK;
	Assert(index < world->PrefabEntityCount);

	Entity* prefab = &world->PrefabEntities[index];
	Assert(HAS_FLAGS(prefab->Flags, EntityFlags_Prefab) && "Sanity check");
	Assert(!HAS_FLAGS(prefab->Flags, EntityFlags_PrefabInstance) && "Sanity check");
	return prefab;
}

static EntityHandle Prefab_InstantiateRecursive(PrefabHandle prefabHandle, EntityHandle parentEntityHandle, EntityHandle prevSiblingEntityHandle)
{
	Entity* prefab = Prefab_Get(prefabHandle);
	if (prefab->Handle == PREFAB_NIL_HANDLE)
	{
		return ENTITY_NIL_HANDLE;
	}

	Entity* entity = Entity_CreateDetached(prefab->Type, prefab->Name);

	// Copy & Initialize Entity Data
	{
		Entity_CopyDataFields(entity, prefab);

		entity->Enabled = true;
		FLAGS_CLEAR(entity->Flags, EntityFlags_Prefab);
		FLAGS_SET(entity->Flags, EntityFlags_PrefabInstance);

		World* world = (World*)g_GameMemory.World;
		if (world->WorldMode == WorldMode_Play)
		{
			Entity_InitExternalSystems(entity->Handle);
		}
	}

	entity->Parent = parentEntityHandle;
	entity->PrevSibling = prevSiblingEntityHandle;
	entity->FirstChild = Prefab_InstantiateRecursive(prefab->FirstChild, entity->Handle, ENTITY_NIL_HANDLE);
	entity->NextSibling = Prefab_InstantiateRecursive(prefab->NextSibling, entity->Parent, entity->Handle);

	return entity->Handle;
}

EntityHandle Prefab_Instantiate(PrefabHandle prefabHandle)
{
	World* world = (World*)g_GameMemory.World;

	EntityHandle instanceHandle = Prefab_InstantiateRecursive(prefabHandle, ENTITY_NIL_HANDLE, ENTITY_NIL_HANDLE);
	Entity_Hierarchy_InsertAsLastChild(instanceHandle, world->Root, false);
	Entity_UpdateWorldTRSRecursive(instanceHandle);
	return instanceHandle;
}

// FIXME(yarik): Currently this is completely broken.
//				 It discards all non-applied changes of prefab instances, while updating them to a newer version of prefab.
void Prefab_UpdateAllInstances(AssetId prefabId)
{
	Asset* prefabAsset = Assets_GetById(prefabId, AssetType_Prefab);
	Assert(prefabAsset->Handle != ASSET_NIL_HANDLE && "Sanity Check");

	Entity* prefabRoot = Prefab_Get(prefabAsset->Prefab.RootHandle);
	Assert(prefabRoot->Handle != PREFAB_NIL_HANDLE && "Sanity Check");
	Assert(HAS_FLAGS(prefabRoot->Flags, EntityFlags_Prefab) && "Sanity Check");

	// Iterate over all entities in a world
	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* instanceRoot = Entity_Get(iterator.Current);

		if (!HAS_FLAGS(instanceRoot->Flags, EntityFlags_PrefabInstance)
			|| instanceRoot->PrefabId != prefabAsset->Id)
		{
			continue;
		}

		Entity* parent = Entity_Get(instanceRoot->Parent);
		Assert(parent->PrefabId != instanceRoot->PrefabId && "Sanity Check");

		// Dispose & Copy & Initialize Instance Root (i.e. Current Entity) Data
		{
			World* world = (World*)g_GameMemory.World;

			if (world->WorldMode == WorldMode_Play)
			{
				Entity_DisposeExternalSystems(instanceRoot->Handle);
			}

			bool enabled = instanceRoot->Enabled;
			Transform savedTransform = instanceRoot->Transform;
			u64 treeTemplateId = instanceRoot->AI.BehaviourTree.TemplateId;
			bool aiIsActive = instanceRoot->AI.IsActive;

			Entity_CopyDataFields(instanceRoot, prefabRoot);

			FLAGS_CLEAR(instanceRoot->Flags, EntityFlags_Prefab);
			FLAGS_SET(instanceRoot->Flags, EntityFlags_PrefabInstance);

			instanceRoot->Enabled = enabled;
			instanceRoot->Name = prefabRoot->Name;
			instanceRoot->Transform = savedTransform;
			instanceRoot->AI.BehaviourTree.TemplateId = treeTemplateId;
			instanceRoot->AI.IsActive = aiIsActive;

			if (world->WorldMode == WorldMode_Play)
			{
				Entity_InitExternalSystems(instanceRoot->Handle);
			}
		}

		Entity_RemoveChildren(instanceRoot->Handle);
		instanceRoot->FirstChild = Prefab_InstantiateRecursive(prefabRoot->FirstChild, instanceRoot->Handle, ENTITY_NIL_HANDLE);
		Entity_UpdateWorldTRSRecursive(instanceRoot->Handle);
		Entity_IteratorSkipCurrentChildren(&iterator);
	}
}

// FIXME(yarik): Currently this is completely broken.
//				 It discards all non-applied changes of prefab instances, while updating them to a newer version of prefab.
void Prefab_UpdateAllInstancesInWorld()
{
	// Iterate over all entities in a world
	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* instanceRoot = Entity_Get(iterator.Current);
		if (!HAS_FLAGS(instanceRoot->Flags, EntityFlags_PrefabInstance))
		{
			continue;
		}

		Entity* parent = Entity_Get(instanceRoot->Parent);
		Assert(parent->PrefabId != instanceRoot->PrefabId && "Sanity Check");

		Asset* prefabAsset = Assets_GetById(instanceRoot->PrefabId, AssetType_Prefab);
		Assert(prefabAsset->Handle != ASSET_NIL_HANDLE && "Sanity Check");

		Entity* prefabRoot = Prefab_Get(prefabAsset->Prefab.RootHandle);
		Assert(prefabRoot->Handle != PREFAB_NIL_HANDLE && "Sanity Check");
		Assert(HAS_FLAGS(prefabRoot->Flags, EntityFlags_Prefab) && "Sanity Check");

		// Dispose & Copy & Initialize Instance Root Data
		{
			World* world = (World*)g_GameMemory.World;

			if (world->WorldMode == WorldMode_Play)
			{
				Entity_DisposeExternalSystems(instanceRoot->Handle);
			}

			bool enabled = instanceRoot->Enabled;
			Transform savedTransform = instanceRoot->Transform;
			u64 treeTemplateId = instanceRoot->AI.BehaviourTree.TemplateId;
			bool aiIsActive = instanceRoot->AI.IsActive;

			Entity_CopyDataFields(instanceRoot, prefabRoot);

			FLAGS_CLEAR(instanceRoot->Flags, EntityFlags_Prefab);
			FLAGS_SET(instanceRoot->Flags, EntityFlags_PrefabInstance);

			instanceRoot->Enabled = enabled;
			instanceRoot->Name = prefabRoot->Name;
			instanceRoot->Transform = savedTransform;
			instanceRoot->AI.BehaviourTree.TemplateId = treeTemplateId;
			instanceRoot->AI.IsActive = aiIsActive;

			if (world->WorldMode == WorldMode_Play)
			{
				Entity_InitExternalSystems(instanceRoot->Handle);
			}
		}

		Entity_RemoveChildren(instanceRoot->Handle);
		instanceRoot->FirstChild = Prefab_InstantiateRecursive(prefabRoot->FirstChild, instanceRoot->Handle, ENTITY_NIL_HANDLE);
		Entity_UpdateWorldTRSRecursive(instanceRoot->Handle);
		Entity_IteratorSkipCurrentChildren(&iterator);
	}
}

void Prefab_Unpack(EntityHandle entityHandle)
{
	Entity* entity = Entity_Get(entityHandle);
	Assert(HAS_FLAGS(entity->Flags, EntityFlags_PrefabInstance) && "Sanity Check");

	Entity* instanceRoot = Prefab_Instance_FindRoot(entity->Handle);
	Assert(instanceRoot != ENTITY_NIL_HANDLE && "Sanity Check");

	AssetId prefabId = instanceRoot->PrefabId;

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, EntityIteratorFlags_DoNotSkipStartingEntity, instanceRoot->Handle);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* currentEntity = Entity_Get(iterator.Current);
		Assert(HAS_FLAGS(currentEntity->Flags, EntityFlags_PrefabInstance) && currentEntity->PrefabId == prefabId && "Sanity Check");

		FLAGS_CLEAR(currentEntity->Flags, EntityFlags_PrefabInstance);
		currentEntity->PrefabId = ASSET_NIL_ID;
	}
}

u64 Prefab_CountEntities(PrefabHandle prefabHandle)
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

PrefabIterator Prefab_Iterator(PrefabHandle prefabHandle)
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

#pragma region Entity
static void Entity_CopyDataFields(Entity* destination, Entity* source)
{
	MemoryCopy(
		((u8*)destination) + offsetof(Entity, DATA_FIELDS_START),
		((u8*)source) + offsetof(Entity, DATA_FIELDS_START),
		offsetof(Entity, DATA_FIELDS_END) - offsetof(Entity, DATA_FIELDS_START));

	// NOTE(yarik): Clear data that SHOULD NOT be copied
	{
		destination->Rigidbody.Ptr = nullptr;

		destination->AI = {};
		destination->AI.IsActive = source->AI.IsActive;
		destination->AI.BehaviourTree.TemplateId = source->AI.BehaviourTree.TemplateId;
		destination->AI.NodeOverridesCount = source->AI.NodeOverridesCount;
		MemoryCopy(destination->AI.NodeOverrides, source->AI.NodeOverrides, sizeof(AINode) * source->AI.NodeOverridesCount);
	}
}

static void Entity_CopyDataFields(EntityHandle destinationHandle, EntityHandle sourceHandle)
{
	Entity_CopyDataFields(
		Entity_Get(destinationHandle),
		Entity_Get(sourceHandle));
}

Entity* Entity_CreateDetached(EntityType type, String name)
{
	World* world = (World*)g_GameMemory.World;

	Entity* entity = &world->Entities[world->NextFreeIndex];

	EntityHandle handle = ENTITY_NIL_HANDLE;
	ENTITY_SET_IDX(handle, world->NextFreeIndex);
	ENTITY_SET_GEN(handle, ENTITY_GEN(entity->Handle) + 1); // NOTE(yarik): All world start with generation 1, because it is incremented here. Should be fixed?

	*entity = {};
	entity->Handle = handle;
	entity->Type = type;
	entity->Name = (name.Size > 0 && name.Data != nullptr) ? name : Str_FromU64(entity->Handle, g_GameMemory.PermanentArena);
	entity->Enabled = true;
	entity->Transform.Position = glm::vec3(0);
	entity->Transform.Rotation = glm::quat(1, 0, 0, 0);
	entity->Transform.Scale = glm::vec3(1.0f, 1.0f, 1.0f);
	entity->WorldTRS = glm::identity<glm::mat4x4>();
	entity->WorldLossyScale = glm::vec3(1, 1, 1);

	// TODO(yarik): REMOVE. Spawn player manually and assign it to world->Player.
	if (entity->Type == EntityType_Player)
	{
		Assert(world->Player == ENTITY_NIL_HANDLE && "There SHOULD NOT be more than ONE Entity of type Player.");
		world->Player = entity->Handle;
		world->ControlledEntity = world->Player;
	}

	world->EntitiesCount++;

	do
	{
		world->NextFreeIndex++;
	}
	while (ENTITY_VALID(&world->Entities[world->NextFreeIndex]));

	world->FurthermostEntityIndex = Max(ENTITY_IDX(entity->Handle), world->FurthermostEntityIndex);

	return entity;
}

void Entity_InitExternalSystems(EntityHandle handle)
{
	Entity* entity = Entity_Get(handle);
	if (!ENTITY_VALID(entity))
	{
		return;
	}

	if (HAS_FLAGS(entity->Components, EntityComponent_Rigidbody))
	{
		entity->Rigidbody.Ptr = Physics_AddRigidbody(handle);
	}

	if (HAS_FLAGS(entity->Components, EntityComponent_AI))
	{
		BehaviourTrees* trees = (BehaviourTrees*)g_GameMemory.BehaviourTrees;

		BehaviourTreeTemplate* treeTemplate = nullptr;

		BehaviourTreeTemplate* current = trees->TemplateList;
		while (current != nullptr)
		{
			if (current->Id == entity->AI.BehaviourTree.TemplateId)
			{
				treeTemplate = current;
				break;
			}

			current = current->Next;
		}

		if (treeTemplate != nullptr)
		{
			entity->AI.BehaviourTree = BT_Tree_Instantiate(treeTemplate, entity->AI.NodeOverrides, entity->AI.NodeOverridesCount);
		}
	}
}

void Entity_DisposeExternalSystems(EntityHandle handle)
{
	Entity* entity = Entity_Get(handle);
	if (!ENTITY_VALID(entity))
	{
		return;
	}

	if (HAS_FLAGS(entity->Components, EntityComponent_Rigidbody))
	{
		Physics_RemoveRigidbody(entity->Rigidbody.Ptr);
		entity->Rigidbody.Ptr = nullptr;
	}

	if (HAS_FLAGS(entity->Components, EntityComponent_AI))
	{
		u64 treeTemplateId = entity->AI.BehaviourTree.TemplateId;

		AINode nodeOverrides[ENTITY_AI_MAX_NODE_OVERRIDES_COUNT];
		u32 nodeOverridesCount = entity->AI.NodeOverridesCount;
		memcpy(nodeOverrides, entity->AI.NodeOverrides, nodeOverridesCount);

		entity->AI = {};
		entity->AI.BehaviourTree.TemplateId = treeTemplateId;
		entity->AI.NodeOverridesCount = nodeOverridesCount;
		memcpy(entity->AI.NodeOverrides, nodeOverrides, nodeOverridesCount);
	}
}

static EntityHandle Entity_CloneRecursive(EntityHandle originalHandle, EntityHandle parent)
{
	Assert((originalHandle & PREFAB_MASK) == 0 && "This function doesn't work with prefabs!");

	Entity* original = Entity_Get(originalHandle);
	if (!ENTITY_VALID(original) || original->Type == EntityType_Root)
	{
		return ENTITY_NIL_HANDLE;
	}

	bool skipNextSibling = false;
	Entity* cloneParent = Entity_Get(parent);
	if (!ENTITY_VALID(cloneParent))
	{
		skipNextSibling = true;
		parent = original->Parent;
	}

	Entity* clone = Entity_CreateDetached(original->Type, Str_Copy(original->Name, g_GameMemory.PermanentArena));

	// Copying
	{
		Entity_CopyDataFields(clone, original);

		if (HAS_FLAGS(original->Flags, EntityFlags_PrefabInstance))
		{
			Entity* instanceRoot = Prefab_Instance_FindRoot(original->Handle);

			bool originalIsInstanceRoot = instanceRoot->Handle == original->Handle;
			bool cloneParentIsPrefabInstance =
				HAS_FLAGS(cloneParent->Flags, EntityFlags_PrefabInstance)
				&& cloneParent->PrefabId == original->PrefabId;

			if (!cloneParentIsPrefabInstance && !originalIsInstanceRoot)
			{
				FLAGS_CLEAR(clone->Flags, EntityFlags_PrefabInstance);
				clone->PrefabId = ASSET_NIL_ID;
			}
		}
	}

	World* world = (World*)g_GameMemory.World;
	if (world->WorldMode == WorldMode_Play)
	{
		Entity_InitExternalSystems(clone->Handle);
	}

	Entity_CloneRecursive(original->FirstChild, clone->Handle);
	if (!skipNextSibling)
	{
		Entity_CloneRecursive(original->NextSibling, parent);
	}

	Entity_Hierarchy_InsertAsLastChild(clone->Handle, parent, false);

	return clone->Handle;
}

EntityHandle Entity_Clone(EntityHandle originalHandle)
{
	return Entity_CloneRecursive(originalHandle, ENTITY_NIL_HANDLE);
}

Entity* Entity_Add(EntityType type, String name, EntityHandle parent)
{
	Entity* entity = Entity_CreateDetached(type, name);

	if (!ENTITY_VALID(Entity_Get(parent)))
	{
		World* world = (World*)g_GameMemory.World;
		parent = world->Root;
	}
	Entity_Hierarchy_InsertAsLastChild(entity->Handle, parent, false);

	return entity;
}

void Entity_Remove(EntityHandle handle)
{
	Assert(!ENTITY_PREFAB(handle) && "Prefab delition is not supported");

	World* world = (World*)g_GameMemory.World;

	Entity* entity = Entity_Get(handle);
	if (!ENTITY_VALID(entity) || entity->Handle == world->Root)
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
					if (world->WorldMode == WorldMode_Play)
					{
						Entity_DisposeExternalSystems(currentEntity->Handle);
					}

					currentEntity->Type = EntityType_Nil;
					world->EntitiesCount--;

					removeCurrent = false;

					if (world->NextFreeIndex > ENTITY_IDX(currentEntity->Handle))
					{
						world->NextFreeIndex = ENTITY_IDX(currentEntity->Handle);
					}
				}
			}
		}
	}

	if (world->WorldMode == WorldMode_Play)
	{
		Entity_DisposeExternalSystems(entity->Handle);
	}

	// NOTE(yarik): Remove ourselves
	entity->Type = EntityType_Nil;
	world->EntitiesCount--;

	if (world->NextFreeIndex > ENTITY_IDX(entity->Handle))
	{
		world->NextFreeIndex = ENTITY_IDX(entity->Handle);
	}

	// NOTE(yarik): If some entity previously removed had FurthermostEntityIndex, find new entity with furthermost index
	if (!ENTITY_VALID(&world->Entities[world->FurthermostEntityIndex]))
	{
		u32 oldFurthermostEntityIndex = world->FurthermostEntityIndex;
		for (i64 idx = world->FurthermostEntityIndex - 1; idx > 0; idx--)
		{
			if (ENTITY_VALID(&world->Entities[idx]))
			{
				world->FurthermostEntityIndex = idx;
				break;
			}
		}

		Assert(world->FurthermostEntityIndex != oldFurthermostEntityIndex
			&& "Couldn't find any valid entity prior to old FurthermostEntityIndex. Even Root entity is absent");
	}
}

void Entity_RemoveChildren(EntityHandle entityHandle)
{
	Entity* entity = Entity_Get(entityHandle);

	// NOTE(yarik): After every Entity_Remove, FirstChild's NextSibling replaces it as the FirstChild
	while (entity->FirstChild != ENTITY_NIL_HANDLE)
	{
		Entity_Remove(entity->FirstChild);
	}
}

Entity* Entity_Get(EntityHandle handle)
{
	World* world = (World*)g_GameMemory.World;
	if (ENTITY_PREFAB(handle))
	{
		// NOTE(yarik): Slightly impacts performs [~500ns -> ~3300ns over 100 iterations]
		world->Entities[0] = Entity{};
		return &world->Entities[0];
	}

	Entity* entity = &world->Entities[ENTITY_IDX(handle)];

	bool entityIsValid = ENTITY_VALID(entity);
	bool handleIsValid =
		handle != ENTITY_NIL_HANDLE
		&& ENTITY_GEN(handle) == ENTITY_GEN(entity->Handle);

	if (!entityIsValid || !handleIsValid)
	{
		// NOTE(yarik): Slightly impacts performs [~500ns -> ~3300ns over 100 iterations]
		world->Entities[0] = Entity{};
		return &world->Entities[0];
	}

	return entity;
}

Entity* Entity_GetByName(String name)
{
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

void Entity_ForceInsert(Entity* entity)
{
	World* world = (World*)g_GameMemory.World;

	u32 index = ENTITY_IDX(entity->Handle);
	world->Entities[index] = *entity;
	world->FurthermostEntityIndex = Max(index, world->FurthermostEntityIndex);
	world->EntitiesCount++;
	world->NextFreeIndex = world->FurthermostEntityIndex + 1;
	Assert(world->NextFreeIndex < MAX_ENTITIES);
	Assert(!ENTITY_VALID(&world->Entities[world->NextFreeIndex]));

	Entity_Get(entity->Handle)->WorldTRS = Entity_BuildWorldTRS(entity->Handle);
	// TODO(yarik): Call Entity_UpdateWorldTRSRecursive?
}


static void Entity_Hierarchy_TransformCoordinateSpace(EntityHandle entityHandle, EntityHandle newParentHandle)
{
	Entity* entity = Entity_Get(entityHandle);
	Entity* parent = Entity_Get(entity->Parent);
	Entity* newParent = Entity_Get(newParentHandle);

	if (!ENTITY_VALID(entity)
		|| !ENTITY_VALID(parent)
		|| !ENTITY_VALID(newParent)
		|| parent->Handle == newParent->Handle)
	{
		return;
	}

	glm::mat4x4 identity = glm::identity<glm::mat4x4>();

	glm::mat4x4 worldTRS = entity->WorldTRS;
	glm::mat4x4 worldTR = glm::translate(identity, entity->Transform.Position) * glm::mat4_cast(entity->Transform.Rotation);
	{
		Entity* current = parent;
		while (ENTITY_VALID(current))
		{
			glm::mat4x4 currentLocalTR = glm::translate(identity, current->Transform.Position) * glm::mat4_cast(current->Transform.Rotation);
			worldTR = currentLocalTR * worldTR;

			current = Entity_Get(current->Parent);
		}
	}

	glm::mat4x4 newParentWorldTRS = newParent->WorldTRS;
	glm::mat4x4 newParentWorldTR = glm::translate(identity, newParent->Transform.Position) * glm::mat4_cast(newParent->Transform.Rotation);
	{
		Entity* current = Entity_Get(newParent->Parent);
		while (ENTITY_VALID(current))
		{
			glm::mat4x4 currentLocalTR = glm::translate(identity, current->Transform.Position) * glm::mat4_cast(current->Transform.Rotation);
			newParentWorldTR = currentLocalTR * newParentWorldTR;

			current = Entity_Get(current->Parent);
		}
	}

	glm::mat4x4 newLocalTRS = glm::inverse(newParentWorldTRS) * worldTRS;
	glm::mat4x4 newLocalTR = glm::inverse(newParentWorldTR) * worldTR;
	glm::mat3x3 newLocalRS = glm::mat3x3(newLocalTRS);
	glm::mat3x3 newLocalR = glm::mat3x3(newLocalTR);
	glm::mat3x3 newLocalSE = glm::inverse(newLocalR) * newLocalRS; // E means Skew.

	entity->Transform.Position = newLocalTRS[3];
	entity->Transform.Rotation = glm::quat_cast(newLocalR);
	// NOTE(yarik): Invalid if there is any skew. Ok for now, but may require fix later.
	entity->Transform.Scale = glm::vec3(newLocalSE[0][0], newLocalSE[1][1], newLocalSE[2][2]);
}

void Entity_Hierarchy_InsertBefore(EntityHandle entityHandle, EntityHandle beforeHandle, bool preserveWorldTransform)
{
	World* world = (World*)g_GameMemory.World;

	Entity* entity = Entity_Get(entityHandle);
	Entity* before = Entity_Get(beforeHandle);

	if (!ENTITY_VALID(entity)
		|| !ENTITY_VALID(before)
		|| entity->Handle == before->Handle
		|| entity->NextSibling == before->Handle
		|| entity->Handle == world->Root
		|| before->Handle == world->Root)
	{
		return;
	}

	if (preserveWorldTransform)
	{
		Entity_Hierarchy_TransformCoordinateSpace(entity->Handle, before->Parent);
	}

	// Handle *entity* old references
	{
		Entity* prev = Entity_Get(entity->PrevSibling);
		Entity* next = Entity_Get(entity->NextSibling);

		prev->NextSibling = next->Handle;
		next->PrevSibling = prev->Handle;

		entity->PrevSibling = ENTITY_NIL_HANDLE;
		entity->NextSibling = ENTITY_NIL_HANDLE;

		Entity* oldParent = Entity_Get(entity->Parent);
		if (oldParent->FirstChild == entity->Handle)
		{
			oldParent->FirstChild = next->Handle;
		}

		entity->Parent = ENTITY_NIL_HANDLE;
	}

	// Handle new parent
	{
		Entity* newParent = Entity_Get(before->Parent);
		Assert(newParent->FirstChild != ENTITY_NIL_HANDLE && "Sanity Check");

		if (newParent->FirstChild == before->Handle)
		{
			newParent->FirstChild = entity->Handle;
		}

		entity->Parent = newParent->Handle;
	}


	// Update references
	{
		Entity* prev = Entity_Get(before->PrevSibling);

		prev->NextSibling = entity->Handle;

		entity->PrevSibling = prev->Handle;
		entity->NextSibling = before->Handle;

		before->PrevSibling = entity->Handle;
	}

	Assert(entity->Parent == before->Parent);
	Assert(entity->NextSibling == before->Handle);
	Assert(before->PrevSibling == entity->Handle);

	// NOTE(yarik): This is not necessary, as the value of 'worldTRS' should remain unchanged after the transformation,
	//				but it's here to detect any invalid changes, should they occur.
	if (preserveWorldTransform)
	{
		Entity_UpdateWorldTRSRecursive(entity->Handle);
	}
}

void Entity_Hierarchy_InsertAfter(EntityHandle entityHandle, EntityHandle afterHandle, bool preserveWorldTransform)
{
	World* world = (World*)g_GameMemory.World;

	Entity* entity = Entity_Get(entityHandle);
	Entity* after = Entity_Get(afterHandle);

	if (!ENTITY_VALID(entity)
		|| !ENTITY_VALID(after)
		|| entity->Handle == after->Handle
		|| entity->PrevSibling == after->Handle
		|| entity->Handle == world->Root
		|| after->Handle == world->Root)
	{
		return;
	}

	if (preserveWorldTransform)
	{
		Entity_Hierarchy_TransformCoordinateSpace(entity->Handle, after->Parent);
	}

	// Handle *entity* old references
	{
		Entity* prev = Entity_Get(entity->PrevSibling);
		Entity* next = Entity_Get(entity->NextSibling);

		prev->NextSibling = next->Handle;
		next->PrevSibling = prev->Handle;

		entity->PrevSibling = ENTITY_NIL_HANDLE;
		entity->NextSibling = ENTITY_NIL_HANDLE;

		Entity* oldParent = Entity_Get(entity->Parent);
		if (oldParent->FirstChild == entity->Handle)
		{
			oldParent->FirstChild = next->Handle;
		}

		entity->Parent = ENTITY_NIL_HANDLE;
	}

	// Handle new parent
	{
		Entity* newParent = Entity_Get(after->Parent);
		Assert(newParent->FirstChild != ENTITY_NIL_HANDLE && "Sanity Check");

		entity->Parent = newParent->Handle;
	}

	// Update references
	{
		Entity* next = Entity_Get(after->NextSibling);

		after->NextSibling = entity->Handle;

		entity->PrevSibling = after->Handle;
		entity->NextSibling = next->Handle;

		next->PrevSibling = entity->Handle;
	}

	Assert(entity->Parent == after->Parent);
	Assert(after->NextSibling == entity->Handle);
	Assert(entity->PrevSibling == after->Handle);

	// NOTE(yarik): This is not necessary, as the value of 'worldTRS' should remain unchanged after the transformation,
	//				but it's here to detect any invalid changes, should they occur.
	if (preserveWorldTransform)
	{
		Entity_UpdateWorldTRSRecursive(entity->Handle);
	}
}

void Entity_Hierarchy_InsertAsFirstChild(EntityHandle entityHandle, EntityHandle newParentHandle, bool preserveWorldTransform)
{
	World* world = (World*)g_GameMemory.World;

	Entity* entity = Entity_Get(entityHandle);
	Entity* newParent = Entity_Get(newParentHandle);

	if (!ENTITY_VALID(entity)
		|| !ENTITY_VALID(newParent)
		|| entity->Handle == world->Root
		|| entity->Handle == newParent->Handle
		|| entity->Handle == newParent->FirstChild)
	{
		return;
	}

	// Check if parent is child of entity
	{
		EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, EntityIteratorFlags_DoNotSkipStartingEntity, entityHandle);
		while (Entity_IteratorNext(&iterator))
		{
			bool isParentChildOfEntity = newParent->Handle == iterator.Current;
			if (isParentChildOfEntity)
			{
				return;
			}
		}
	}

	if (preserveWorldTransform)
	{
		Entity_Hierarchy_TransformCoordinateSpace(entity->Handle, newParent->Handle);
	}

	Entity* firstChild = Entity_Get(newParent->FirstChild);
	if (ENTITY_VALID(firstChild))
	{
		Entity_Hierarchy_InsertBefore(entity->Handle, firstChild->Handle, false);
	}
	else
	{
		// Handle *entity* old references
		{
			Entity* prev = Entity_Get(entity->PrevSibling);
			Entity* next = Entity_Get(entity->NextSibling);

			prev->NextSibling = next->Handle;
			next->PrevSibling = prev->Handle;

			entity->PrevSibling = ENTITY_NIL_HANDLE;
			entity->NextSibling = ENTITY_NIL_HANDLE;

			Entity* oldParent = Entity_Get(entity->Parent);
			if (oldParent->FirstChild == entity->Handle)
			{
				oldParent->FirstChild = next->Handle;
			}

			entity->Parent = ENTITY_NIL_HANDLE;
		}

		newParent->FirstChild = entity->Handle;
		entity->Parent = newParent->Handle;
	}

	// NOTE(yarik): This is not necessary, as the value of 'worldTRS' should remain unchanged after the transformation,
	//				but it's here to detect any invalid changes, should they occur.
	if (preserveWorldTransform)
	{
		Entity_UpdateWorldTRSRecursive(entity->Handle);
	}
}

void Entity_Hierarchy_InsertAsLastChild(EntityHandle entityHandle, EntityHandle newParentHandle, bool preserveWorldTransform)
{
	World* world = (World*)g_GameMemory.World;

	Entity* entity = Entity_Get(entityHandle);
	Entity* newParent = Entity_Get(newParentHandle);

	if (!ENTITY_VALID(entity)
		|| !ENTITY_VALID(newParent)
		|| entity->Handle == newParent->Handle
		|| entity->Handle == world->Root)
	{
		return;
	}

	// Check if parent is child of entity
	{
		EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, EntityIteratorFlags_DoNotSkipStartingEntity, entityHandle);
		while (Entity_IteratorNext(&iterator))
		{
			bool isParentChildOfEntity = newParent->Handle == iterator.Current;
			if (isParentChildOfEntity)
			{
				return;
			}
		}
	}

	if (preserveWorldTransform)
	{
		Entity_Hierarchy_TransformCoordinateSpace(entity->Handle, newParent->Handle);
	}

	Entity* firstChild = Entity_Get(newParent->FirstChild);
	if (ENTITY_VALID(firstChild))
	{
		Entity* lastChild = firstChild;
		while (ENTITY_VALID(Entity_Get(lastChild->NextSibling)))
		{
			lastChild = Entity_Get(lastChild->NextSibling);
		}

		if (lastChild->Handle != entity->Handle)
		{
			Entity_Hierarchy_InsertAfter(entity->Handle, lastChild->Handle, false);
		}
	}
	else
	{
		// Handle *entity* old references
		{
			Entity* prev = Entity_Get(entity->PrevSibling);
			Entity* next = Entity_Get(entity->NextSibling);

			prev->NextSibling = next->Handle;
			next->PrevSibling = prev->Handle;

			entity->PrevSibling = ENTITY_NIL_HANDLE;
			entity->NextSibling = ENTITY_NIL_HANDLE;

			Entity* oldParent = Entity_Get(entity->Parent);
			if (oldParent->FirstChild == entity->Handle)
			{
				oldParent->FirstChild = next->Handle;
			}

			entity->Parent = ENTITY_NIL_HANDLE;
		}

		newParent->FirstChild = entity->Handle;
		entity->Parent = newParent->Handle;
	}

	// NOTE(yarik): This is not necessary, as the value of 'worldTRS' should remain unchanged after the transformation,
	//				but it's here to detect any invalid changes, should they occur.
	if (preserveWorldTransform)
	{
		Entity_UpdateWorldTRSRecursive(entity->Handle);
	}
}

EntityHandle Entity_FindRoom(glm::vec2 flatPosition)
{
	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* room = Entity_Get(iterator.Current);
		if (room->Type != EntityType_Room) continue;

		if (PointInPolygon(flatPosition, room->Data.Room.Vertices, room->Data.Room.VerticesCount, room->Data.Room.Triangles))
		{
			return room->Handle;
		}
	}

	return ENTITY_NIL_HANDLE;
}

bool Entity_RoomContains(EntityHandle roomHandle, glm::vec2 flatPosition)
{
	Entity* room = Entity_Get(roomHandle);
	return room->Type == EntityType_Room
		? PointInPolygon(flatPosition, room->Data.Room.Vertices, room->Data.Room.VerticesCount, room->Data.Room.Triangles)
		: false;
}

EntityHandle Entity_FindRoom(EntityHandle entityHandle)
{
	Entity* entity = Entity_Get(entityHandle);
	if (entity->Handle == ENTITY_NIL_HANDLE) return ENTITY_NIL_HANDLE;

	glm::vec2 flatPosition = glm::vec2(entity->WorldTRS[3].x, entity->WorldTRS[3].z);

	return Entity_FindRoom(flatPosition);
}

#pragma endregion

#pragma region EntityIterator

EntityIterator Entity_Iterator(EntityIteratorType type, EntityIteratorFlags flags, EntityHandle startingHandle)
{
	World* world = (World*)g_GameMemory.World;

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
			Entity* furthermostEntity = &world->Entities[world->FurthermostEntityIndex];
			iterator.StartingHandle = furthermostEntity->Handle;
			Assert(ENTITY_VALID(furthermostEntity));
		}
		else
		{
			iterator.StartingHandle = world->Root;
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
			if (HAS_FLAGS(iterator->Flags, EntityIteratorFlags_Hierarchical_SkipDisabled)
				&& !Entity_Get(iterator->Current)->Enabled)
			{
				// NOTE(yarik): Immediately stop iterating, if we are skipping disabled world
				//				and StartingEntity is disabled
				return false;
			}
		}

		if (HAS_FLAGS(iterator->Flags, EntityIteratorFlags_DoNotSkipStartingEntity)
			&& !iterator->ProcessedStartingEntity)
		{
			iterator->ProcessedStartingEntity = true;
			return true;
		}
	}

	World* world = (World*)g_GameMemory.World;

	switch (iterator->Type)
	{
		case EntityIteratorType_Linear:
		{
			u64 nextIndex = ENTITY_IDX(iterator->Current) + 1;
			Entity* nextEntity;
			do
			{
				if (nextIndex > world->FurthermostEntityIndex)
				{
					// No more world ahead
					return false;
				}

				nextEntity = &world->Entities[nextIndex++];
			}
			while (!ENTITY_VALID(nextEntity)); // Skip invalid World in sparse Entity array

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
			else if (currentEntity->Handle == iterator->StartingHandle) // Iterator finished
			{
				return false;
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
					//				and there are no other world left.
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
				goto EntityIterator_Hierarchical_SkipProcessedParent;
			}

			if (HAS_FLAGS(iterator->Flags, EntityIteratorFlags_Hierarchical_SkipDisabled)
				&& !Entity_Get(iterator->Current)->Enabled)
			{
				// NOTE(yarik): Here iterator->Current is a new Entity, selected in the preceding IFs
				skipCurrentEntity = true;
				goto EntityIterator_Hierarchical_SkipDisabledEntity;
			}
		} break;

		case EntityIteratorType_ReversedLinear:
		{
			u64 nextIndex = ENTITY_IDX(iterator->Current) - 1;
			Entity* nextEntity;
			do
			{
				if (nextIndex <= ENTITY_IDX(world->Root))
				{
					// No more world ahead
					return false;
				}

				nextEntity = &world->Entities[nextIndex--];
			} while (!ENTITY_VALID(nextEntity)); // Skip invalid World in sparse Entity array

			iterator->Current = nextEntity->Handle;
		} break;
	}

	return true;
}

void Entity_IteratorSkipCurrentChildren(EntityIterator* iterator)
{
	if (iterator->Type == EntityIteratorType_Hierarchical)
	{
		iterator->Hierarchical.Popped = true;
	}
}

#pragma endregion

// FIXME(yarik): Many functions here incorectly validate World
#pragma region Transforms

void Entity_UpdateWorldTRSRecursive(EntityHandle handle, glm::mat4x4* parentTRS, glm::mat3x3* parentRS, glm::quat* parentWorldRotation)
{
	Entity* entity = Entity_Get(handle);

	glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), entity->Transform.Position);
	glm::mat4x4 rotation = glm::mat4_cast(entity->Transform.Rotation);
	glm::mat4x4 scale = glm::mat4x4
	{
		entity->Transform.Scale.x, 0.0f, 0.0f, 0.0f,
		0.0f, entity->Transform.Scale.y, 0.0f, 0.0f,
		0.0f, 0.0f, entity->Transform.Scale.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	glm::mat4x4 localRS = rotation * scale;
	glm::mat4x4 localTRS = translation * localRS;
	entity->WorldTRS = *parentTRS * localTRS;

	// ====== Lossy Scale ======

	glm::quat worldRotation = *parentWorldRotation * entity->Transform.Rotation;
	glm::mat3x3 worldRS = *parentRS * glm::mat3x3(localRS);

	glm::mat3x3 worldRotationInverse = glm::mat3_cast(glm::inverse(worldRotation));
	glm::mat3x3 scaleAndSkew = worldRotationInverse * worldRS;
	entity->WorldLossyScale = glm::vec3(scaleAndSkew[0][0], scaleAndSkew[1][1], scaleAndSkew[2][2]);

	if (entity->FirstChild != ENTITY_NIL_HANDLE)
	{
		Entity_UpdateWorldTRSRecursive(entity->FirstChild, &entity->WorldTRS, &worldRS, &worldRotation);
	}

	if (entity->NextSibling != ENTITY_NIL_HANDLE)
	{
		Entity_UpdateWorldTRSRecursive(entity->NextSibling, parentTRS, parentRS, parentWorldRotation);
	}
}

void Entity_UpdateWorldTRSRecursive(EntityHandle handle)
{
	Entity* entity = Entity_Get(handle);

	glm::mat4x4 translation = glm::translate(glm::mat4(1.0f), entity->Transform.Position);
	glm::mat4x4 rotation = glm::mat4_cast(entity->Transform.Rotation);
	glm::mat4x4 scale = glm::mat4x4
	{
		entity->Transform.Scale.x, 0.0f, 0.0f, 0.0f,
		0.0f, entity->Transform.Scale.y, 0.0f, 0.0f,
		0.0f, 0.0f, entity->Transform.Scale.z, 0.0f,
		0.0f, 0.0f, 0.0f, 1.0f
	};

	glm::mat4x4 localRS = rotation * scale;
	glm::mat4x4 localTRS = translation * localRS;

	Entity* parent = Entity_Get(entity->Parent);

	glm::mat4x4 parentTRS = ENTITY_VALID(parent)
		? parent->WorldTRS
		: glm::identity<glm::mat4x4>();
	entity->WorldTRS = parentTRS * localTRS;

	// ====== Lossy Scale ======

	glm::quat worldRotation = entity->Transform.Rotation;
	glm::mat3x3 worldRS = localRS;

	while (ENTITY_VALID(parent))
	{
		glm::quat parentRotation = parent->Transform.Rotation;
		glm::mat3x3 parentScaleMatrix = glm::mat3x3
		{
			parent->Transform.Scale.x, 0.0f, 0.0f,
			0.0f, parent->Transform.Scale.y, 0.0f,
			0.0f, 0.0f, parent->Transform.Scale.z
		};
		glm::mat3x3 parentRS = glm::mat3_cast(parentRotation) * parentScaleMatrix;

		worldRotation = parentRotation * worldRotation;
		worldRS = parentRS * worldRS;

		parent = Entity_Get(parent->Parent);
	}

	glm::mat3x3 worldRotationInverse = glm::mat3_cast(glm::inverse(worldRotation));
	glm::mat3x3 scaleAndSkew = worldRotationInverse * worldRS;
	entity->WorldLossyScale = glm::vec3(scaleAndSkew[0][0], scaleAndSkew[1][1], scaleAndSkew[2][2]);

	if (entity->FirstChild != ENTITY_NIL_HANDLE)
	{
		Entity_UpdateWorldTRSRecursive(entity->FirstChild, &entity->WorldTRS, &worldRS, &worldRotation);
	}
}

glm::mat4x4 Entity_BuildLocalTRS(EntityHandle handle)
{
	Entity* entity = Entity_Get(handle);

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

glm::mat4x4 Entity_BuildWorldTRS(EntityHandle handle)
{
	bool isPrefab = HAS_BIT(handle, PREFAB_BIT);
	EntityHandle nil = isPrefab ? PREFAB_NIL_HANDLE : ENTITY_NIL_HANDLE;
	Entity* (*entityReferenceFunction)(EntityHandle);
	entityReferenceFunction = isPrefab ? Prefab_Get : Entity_Get;

	Entity* entity = entityReferenceFunction(handle);

	glm::vec3 entityScale = handle == nil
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

	Entity* parent = entityReferenceFunction(entity->Parent);
	if (parent->Type == EntityType_Root)
	{
		return localTRS;
	}

	glm::mat4x4 worldTRS = localTRS;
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

void Entity_SetWorldTransform(EntityHandle handle, glm::mat4x4* worldTransform)
{
	Entity* entity = Entity_Get(handle);

	glm::mat4 parentWorld = Entity_BuildWorldTRS(entity->Parent);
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

	// FIXME(yarik): WTF is this? Shouldn't it set WorldTransform?
	entity->WorldTRS = *worldTransform;
}

Transform Entity_GetWorldPose(EntityHandle handle)
{
	Entity* entity = Entity_Get(handle);

	glm::vec3 worldPosition = glm::vec3(entity->WorldTRS[3]);

	// NOTE(yarik): World Rotation should be calculated directly
	//				from hierarchy, in order to ignore possible shear.
	glm::quat worldRotation = glm::normalize(entity->Transform.Rotation);

	Entity* parent = Entity_Get(entity->Parent);
	while (ENTITY_VALID(parent))
	{
		worldRotation = glm::normalize(parent->Transform.Rotation) * worldRotation;

		parent = Entity_Get(parent->Parent);
	}

	Transform transform = {};
	transform.Position = worldPosition;
	transform.Rotation = glm::normalize(worldRotation);
	transform.Scale = glm::vec3(1.0f);

	return transform;
}

void Entity_SetWorldPose(EntityHandle handle, Transform worldPose)
{
	Entity* entity = Entity_Get(handle);

	glm::mat4 world =
		glm::translate(glm::mat4(1.0f), worldPose.Position) *
		glm::mat4_cast(glm::normalize(worldPose.Rotation));

	Entity* parent = Entity_Get(entity->Parent);
	if (parent != ENTITY_NIL_HANDLE && parent->Type != EntityType_Root)
	{
		world = glm::inverse(parent->WorldTRS) * world;
	}

	glm::vec3 localPos = glm::vec3(world[3]);

	glm::mat3 basis(world);

	basis[0] = glm::normalize(basis[0]);
	basis[1] = glm::normalize(basis[1]);
	basis[2] = glm::normalize(basis[2]);

	glm::quat localRot = glm::normalize(glm::quat_cast(basis));

	entity->Transform.Position = localPos;
	entity->Transform.Rotation = localRot;

	Entity_UpdateWorldTRSRecursive(handle);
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

#pragma region World

static void World_Save()
{
	World* world = (World*)g_GameMemory.World;

	PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);
	String worldDir = Path_Format(
		g_GameMemory.FrameArena, pathStyle,
		"%S/" WORLDS_DIR_NAME "/%I64u_%S",
		g_GameMemory.Config.DataPath, world->Info.Id, world->Info.Name);

	Path_DeleteDirectory(worldDir);
	Path_CreateDirectory(worldDir);

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, EntityIteratorFlags_DoNotSkipStartingEntity);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* entity = Entity_Get(iterator.Current);

		String entityPath = Path_Format(
			g_GameMemory.FrameArena, pathStyle,
			"%S/%u_%S.ntt",
			worldDir, entity->Handle, entity->Name);

		SerializeToFile(entityPath, entity, g_GameMemory.PermanentArena);
	}
}

static void World_Load(u64 id)
{
	World* world = (World*)g_GameMemory.World;
	world->Started = false;

	PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);

	WorldInfo info = WorldInfo{};
	String worldDir = String{};
	{
		String worldsDir = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/" WORLDS_DIR_NAME, g_GameMemory.Config.DataPath);

		u64 count = 0;
		String* subDirs = Path_ListSubdirs(worldsDir, &count);

		bool found = false;
		for (u32 i = 0; i < count; i++)
		{
			u64 readId = 0;
			char name[513] = { 0 };

			if (sscanf(Str_ToCStr(subDirs[i]), "%llu_%512s", &readId, name) == 2)
			{
				if (readId == id)
				{
					worldDir = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/%S", worldsDir, subDirs[i]);
					info.Id = readId;
					info.Name = Str_Copy(Str_FromCStr(name), g_GameMemory.PermanentArena);
					found = true;
					break;
				}
			}
		}
		Assert(found && "No world exists for given Id");
	}

	world->Info = info;

	u64 fileCount = 0;
	String* files = Path_ListFiles(worldDir, &fileCount);

	Marker marker = Arena_Marker(g_GameMemory.FrameArena);

	for (u32 i = 0; i < fileCount; i++)
	{
		String fileName = files[i];
		FileExtension extension = Path_GetExtension(fileName);

		switch (extension)
		{
			case FileExtension_NTT:
			{
				String entityPath = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/%S", worldDir, fileName);

				String readingData = File_Read(entityPath, g_GameMemory.FrameArena);
				if (readingData.Size < 1)
				{
					break;
				}

				Entity entity = *Entity_Get(ENTITY_NIL_HANDLE);
				DeserializeFromMemory(readingData, &entity, g_GameMemory.PermanentArena);

				Entity_ForceInsert(&entity);
			}
			break;
		}

		Arena_Free(g_GameMemory.FrameArena, marker);
	}

	u64 geometryEntitiesCount = 0;

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* current = Entity_Get(iterator.Current);

		// TODO(yarik): REMOVE. This info would be deserialized
		if (current->Type == EntityType_Player)
		{
			// TODO(yarik): Log Warning/Error
			Assert(world->Player == ENTITY_NIL_HANDLE && "There SHOULD BE only ONE Player Entity.");

			world->Player = current->Handle;
			world->ControlledEntity = current->Handle;
		}
		else if (current->Type == EntityType_Geometry)
		{
			geometryEntitiesCount++;
		}
	}

	// NOTE(yarik): We are searching for a first free index. So, 'i <= world->FurthermostEntityIndex+1' is valid,
	//				because 'world->FurthermostEntityIndex+1' SHOULD BE a free index
	for (u32 i = 2; i <= world->FurthermostEntityIndex+1; i++)
	{
		if (!ENTITY_VALID(&world->Entities[i]))
		{
			world->NextFreeIndex = i;
			break;
		}
	}

// FIXME(yarik): Currently this is completely broken
#if 0
	// Update all prefab instances in world
	Prefab_UpdateAllInstancesInWorld();
#endif

	// NOTE(yarik): Needed to update WorldLossyScale of entities
	Entity_UpdateWorldTRSRecursive(world->Root);

	// Build NavMesh and load it to the GPU
	if (geometryEntitiesCount > 0)
	{
		NavigationSettings* settings = (NavigationSettings*)g_GameMemory.NavigationSettings;
		world->NavMesh = Navigation_BuildNavMesh(settings, world->Root);
		if (world->NavMesh != nullptr)
		{
			world->PolyMeshDetailMesh = Navigation_UploadPolyMeshDetailToGpu(world->NavMesh);
		}
		else
		{
			SDL_Log("Failed to build a NavMesh");
		}
	}
}

void World_Unload()
{
	World* world = (World*)g_GameMemory.World;

	memset(world->Entities + 2, 0, sizeof(Entity) * (world->FurthermostEntityIndex - 1));
	world->FurthermostEntityIndex = 1;
	world->NextFreeIndex = 2;
	world->Entities[1].FirstChild = ENTITY_NIL_HANDLE;

	world->Player = ENTITY_NIL_HANDLE;
	world->ControlledEntity = ENTITY_NIL_HANDLE;

	world->Info = WorldInfo{};
}

void World_SubmitCommand(WorldCommand command)
{
	World* world = (World*)g_GameMemory.World;
	world->DeferredCommand = command;
}

void World_HandleDeferredCommand()
{
	World* world = (World*)g_GameMemory.World;
	WorldCommand command = world->DeferredCommand;

	switch (command.Type)
	{
		case WorldCommand_None:
			return;

		case WorldCommand_Load:
		{
			World_Unload();
			World_Load(command.Load.Target);
		}
		break;

		case WorldCommand_Save:
		{
			World_Save();
		}
		break;

		case WorldCommand_New:
		{
			World_Unload();
			world->Info.Name = Str_Copy(command.New.Name, g_GameMemory.PermanentArena);
			world->Info.Id = Random_U64();
		}
		break;

		case WorldCommand_Reload:
		{
			u64 id = world->Info.Id;
			World_Unload();
			World_Load(id);
		}
		break;

		case WorldCommand_SwitchMode:
		{
			WorldMode currentMode = world->WorldMode;

			if (currentMode == WorldMode_Edit)
			{
				World_Save();

				Entity_UpdateWorldTRSRecursive(world->Root);

				EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical);
				while (Entity_IteratorNext(&iterator))
				{
					Entity_InitExternalSystems(iterator.Current);
				}

				world->WorldMode = WorldMode_Play;
			}
			else if (currentMode == WorldMode_Play)
			{
				EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical);
				while (Entity_IteratorNext(&iterator))
				{
					Entity_DisposeExternalSystems(iterator.Current);
				}

				BehaviourTrees* trees = (BehaviourTrees*)g_GameMemory.BehaviourTrees;
				Arena_Clear(trees->BehaviourTreeArena);

				u64 id = world->Info.Id;
				World_Unload();
				World_Load(id);
				world->WorldMode = WorldMode_Edit;
			}
			else
			{
				Assert(false && "Unreachable");
			}
		}
		break;

		default:
			Assert(false && "Unsupported World Command!");
	}

	world->DeferredCommand = WorldCommand{};
}

WorldInfo* World_ListAllWorlds(Arena* arena, u64* outCount)
{
	PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);
	String worldsDir = Path_Format(g_GameMemory.FrameArena, pathStyle, "%S/" WORLDS_DIR_NAME, g_GameMemory.Config.DataPath);

	String* subDirs = Path_ListSubdirs(worldsDir, outCount);

	WorldInfo* out = ALLOC(arena, WorldInfo, *outCount);

	for (u32 i = 0; i < *outCount; i++)
	{
		u64 id = 0;
		char name[513] = { 0 };

		if (sscanf(Str_ToCStr(subDirs[i]), "%llu_%512s", &id, name) == 2)
		{
			out[i].Id = id;
			out[i].Name = Str_Copy(Str_FromCStr(name), arena);
		}
	}

	return out;
}
#pragma endregion

#pragma region Coroutines

void Coroutine_Init()
{
	Coroutines* coroutines = ALLOC(g_GameMemory.PermanentArena, Coroutines, 1);
	g_GameMemory.Coroutines = coroutines;
	*coroutines = Coroutines{};

	Allocator backingAllocator = Wrap(AllocatorType_Arena, g_GameMemory.PermanentArena);
	coroutines->CoroutinePool = Pool_InitAllocator(backingAllocator, sizeof(Coroutine), 32);
}

u64 Coroutine_Start_INTERNAL(String name, EntityHandle attachedEntity, void* dataPtr, u64 dataSize, CoroutineFunction func)
{
	Coroutines* coroutines = (Coroutines*)g_GameMemory.Coroutines;

	Coroutine* coroutine = (Coroutine*)Pool_Alloc(coroutines->CoroutinePool, sizeof(Coroutine));
	MemoryZeroStruct(coroutine);
	coroutine->Id = Random_U64();
	coroutine->Status = CoroutineStatus_Submitted;
	coroutine->AttachedEntity = attachedEntity;
	coroutine->Name = Str(coroutine->NameBuffer, name.Size);
	MemoryCopy(coroutine->NameBuffer, name.Data, Min(name.Size, COROUTINE_NAME_SIZE));

	coroutine->Function = func;

	Assert(dataSize <= COROUTINE_DATA_SIZE);
	MemoryCopy(coroutine->Data, dataPtr, dataSize);

	// Add to Linked List
	DLLPushBack(coroutines->List.First, coroutines->List.Last, coroutine);
	coroutines->List.Count++;

	return coroutine->Id;
}

void Coroutine_UpdateAll()
{
	Coroutines* coroutines = (Coroutines*)g_GameMemory.Coroutines;

	// Remove Completed Coroutines
	{
		Coroutine* coroutine = coroutines->List.First;
		while (coroutine != nullptr)
		{
			// Save next before coroutine removal from list
			Coroutine* next = coroutine->Next;

			if (coroutine->Status == CoroutineStatus_Completed)
			{
				DLLRemove(coroutines->List.First, coroutines->List.Last, coroutine);
				coroutines->List.Count--;

				Pool_Free(coroutines->CoroutinePool, coroutine);
			}

			coroutine = next;
		}
	}

	// Update All Coroutines
	{
		Coroutine* coroutine = coroutines->List.First;
		while (coroutine != nullptr)
		{
			if (coroutine->Status == CoroutineStatus_Submitted)
			{
				coroutine->Status = CoroutineStatus_InProgress;
			}

			if (coroutine->Status == CoroutineStatus_InProgress)
			{
				Assert(coroutine->Function != nullptr && "Sanity Check");

				bool completed = coroutine->Function(coroutine->Data);
				if (completed)
				{
					coroutine->Status = CoroutineStatus_Completed;
				}
			}

			coroutine = coroutine->Next;
		}
	}
}

Coroutine* Coroutine_GetById(u64 id)
{
	Coroutines* coroutines = (Coroutines*)g_GameMemory.Coroutines;

	Coroutine* coroutine = coroutines->List.First;
	while (coroutine != nullptr)
	{
		if (coroutine->Id == id)
		{
			return coroutine;
		}

		coroutine = coroutine->Next;
	}

	return nullptr;
}

bool Coroutine_Exists(u64 id)
{
	Coroutine* coroutine = Coroutine_GetById(id);
	return coroutine != nullptr;
}

#pragma endregion

#pragma region Entity Interactions

struct AnimateDoorCoroutine
{
	EntityHandle Door;
	f32 StateChangeStartTime;
	glm::mat4x4 StartingWorldTRS;
	glm::quat StartingWorldRotation;
};

static COROUTINE(Entity_InteractWithDoor_AnimateDoor)
{
	AnimateDoorCoroutine* data = (AnimateDoorCoroutine*)dataPtr;

	Entity* targetDoor = Entity_Get(data->Door);
	if (targetDoor->Handle == ENTITY_NIL_HANDLE)
	{
		// Failed
		return true;
	}

	glm::vec3 targetOffset = targetDoor->Data.Door.IsOpen
		? targetOffset = targetDoor->Data.Door.OpenPositionOffset
		: targetOffset = -targetDoor->Data.Door.OpenPositionOffset;

	const f32 duration = 2.0f;
	f32 seconds = SDL_GetTicks() / 1000.0f;
	f32 t = (seconds - data->StateChangeStartTime) / duration;

	f32 tt = -2 * t + 2;
	t = t < 0.5
		? 8 * t * t * t * t
		: 1 - (tt * tt * tt * tt) / 2;

	glm::vec3 startPosition = data->StartingWorldTRS[3];
	glm::vec3 targetPosition = data->StartingWorldTRS * glm::vec4(targetOffset, 1.0f);
	Physics_Teleport(targetDoor->Rigidbody.Ptr,
		glm::mix(startPosition, targetPosition, Min(t, 1.0f)),
		data->StartingWorldRotation);

	if (t >= 0.9995f)
	{
		targetDoor->Data.Door.IsOpen = !targetDoor->Data.Door.IsOpen;
		targetDoor->Data.Door.IsChangingState = false;
		return true;
	}

	return false;
}

void Entity_InteractWithDoor(EntityHandle doorHandle)
{
	Entity* door = Entity_Get(doorHandle);
	Assert(door->Handle != ENTITY_NIL_HANDLE);
	Assert(door->Type == EntityType_Door);
	
	if (door->Data.Door.IsChangingState)
	{
		return;
	}

	AnimateDoorCoroutine data{};
	{
		data.Door = door->Handle;
		f32 seconds = SDL_GetTicks() / 1000.0f;
		data.StateChangeStartTime = seconds;
		data.StartingWorldTRS = door->WorldTRS;
		data.StartingWorldRotation = Entity_GetWorldPose(door->Handle).Rotation;
	}

	door->Data.Door.IsChangingState = true;

	Coroutine_Start(
		STR("Animate Door"),
		door->Handle,
		AnimateDoorCoroutine, &data,
		Entity_InteractWithDoor_AnimateDoor
	);
}

void Entity_InteractWithLightSwitch(EntityHandle interactHandle)
{
	Entity* interact = Entity_Get(interactHandle);
	Assert(interact->Handle != ENTITY_NIL_HANDLE);
	Assert(interact->Type == EntityType_Interact);

	bool enableLights = interact->Data.Interact.ParamsDynamic[0].Bool;

	for (i32 i = 0; i < INTERACT_PARAM_COUNT; i++)
	{
		Entity* light = Entity_Get(interact->Data.Interact.ParamsStatic[i].Entity);
		if (light->Handle != ENTITY_NIL_HANDLE)
		{
			Assert(light->Type == EntityType_Light);
			light->Enabled = enableLights;
		}
	}

	// Clear dynamic params
	MemoryZero(interact->Data.Interact.ParamsDynamic, sizeof(interact->Data.Interact.ParamsDynamic));
}

struct AnimatePropCoroutine
{
	EntityHandle Prop;
	EntityHandle Holder;
	f32 StartTime;
	glm::vec3 StartPosition;
	glm::quat StartRotation;
};

static COROUTINE(Entity_TakeProp_AnimateProp)
{
	AnimatePropCoroutine* data = (AnimatePropCoroutine*)dataPtr;

	Entity* prop = Entity_Get(data->Prop);
	Entity* holder = Entity_Get(data->Holder);

	if (prop->Handle == ENTITY_NIL_HANDLE
		|| holder->Handle == ENTITY_NIL_HANDLE)
	{
		// Failed
		return true;
	}

	const f32 duration = 2.0f;
	f32 seconds = SDL_GetTicks() / 1000.0f;
	f32 t = (seconds - data->StartTime) / duration;

	glm::vec3 targetPosition = glm::vec3(holder->WorldTRS * glm::vec4(0, 1, -0.5f, 1));

	if (t < 1)
	{
		Physics_Teleport(prop->Rigidbody.Ptr,
			glm::mix(data->StartPosition, targetPosition, t),
			glm::slerp(data->StartRotation, holder->Transform.Rotation, t)
		);

		return false;
	}
	else
	{
		Physics_Teleport(prop->Rigidbody.Ptr, targetPosition, holder->Transform.Rotation);
		Physics_Pause(prop->Rigidbody.Ptr);

		prop->Data.Prop.IsAnimating = false;

		holder->HeldProp = prop->Handle;
		holder->MoveSpeed = ENTITY_MOVE_SPEED_SLOW;

		return true;
	}
}

void Entity_TakeProp(EntityHandle holderHandle, EntityHandle propHandle)
{
	Entity* holder = Entity_Get(holderHandle);
	Assert(holder->Handle != ENTITY_NIL_HANDLE);
	Assert(holder->HeldProp == ENTITY_NIL_HANDLE);

	Entity* prop = Entity_Get(propHandle);
	Assert(prop->Handle != ENTITY_NIL_HANDLE);
	Assert(prop->Type == EntityType_Prop);

	if (prop->Data.Prop.IsAnimating)
	{
		return;
	}

	AnimatePropCoroutine coroutineData{};
	{
		f32 seconds = SDL_GetTicks() / 1000.0f;
		Transform pose = Entity_GetWorldPose(prop->Handle);

		coroutineData.Prop = prop->Handle;
		coroutineData.Holder = holder->Handle;
		coroutineData.StartTime = seconds;
		coroutineData.StartPosition = pose.Position;
		coroutineData.StartRotation = pose.Rotation;
	}

	Entity_Hierarchy_InsertAsLastChild(prop->Handle, holder->Handle);

	Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Kinematic);
	Physics_SetVelocity(prop->Rigidbody.Ptr, glm::vec3(0));

	prop->Data.Prop.IsAnimating = true;
	holder->MoveSpeed = 0.0f; // Freeze the Holder until Prop is picked up

	Coroutine_Start(
		STR("Animate Prop"),
		prop->Handle,
		AnimatePropCoroutine, &coroutineData,
		Entity_TakeProp_AnimateProp
	);
}

void Entity_DropProp(EntityHandle holderHandle)
{
	Entity* holder = Entity_Get(holderHandle);
	Assert(holder->Handle != ENTITY_NIL_HANDLE);
	
	if (holder->HeldProp == ENTITY_NIL_HANDLE)
	{
		return;
	}

	Entity* prop = Entity_Get(holder->HeldProp);
	Assert(prop->Handle != ENTITY_NIL_HANDLE);

	World* world = (World*)g_GameMemory.World;

	Transform pose = Entity_GetWorldPose(prop->Handle);
	Entity_Hierarchy_InsertAsLastChild(prop->Handle, world->Root);

	Physics_Teleport(prop->Rigidbody.Ptr, pose.Position, pose.Rotation);
	Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Dynamic);
	Physics_UnPause(prop->Rigidbody.Ptr);

	holder->HeldProp = ENTITY_NIL_HANDLE;
	holder->MoveSpeed = ENTITY_MOVE_SPEED_NORMAL;
}

#pragma endregion

String PropType_ToString(PropType type)
{
	String typeName;
	switch (type)
	{
	case PropType_Invalid:
		typeName = STR("Invalid");
		break;

#define X(name, value)							\
	case PropType_##name :					\
			typeName = STR(#name);\
			break;
		PropType_VALUES()
#undef X

	default:
		typeName = STR("PropType_CASE IS NOT IMPLEMENTED OR INVALID");
		Assert(false && "Case for that PropType isn't implemented or invalid");
		break;
	}
	return typeName;
}

String EntityType_ToString(EntityType type)
{
	String typeName;
	switch (type)
	{
	case EntityType_Nil:
		typeName = STR("Nil");
		break;
	case EntityType_Root:
		typeName = STR("Root");
		break;

#define X(name, value)							\
	case EntityType_##name :					\
			typeName = STR(#name);\
			break;
	EntityType_VALUES()
#undef X

	default:
		typeName = STR("EntityType_CASE IS NOT IMPLEMENTED OR INVALID");
		Assert(false && "Case for that EntityType isn't implemented or invalid");
		break;
	}
	return typeName;
}

String DoorType_ToString(DoorType type)
{
	String typeName;
	switch (type)
	{
	case DoorType_None:
		typeName = STR("None");
		break;
	case DoorType_Default:
		typeName = STR("Default");
		break;
	case DoorType_RatDoor:
		typeName = STR("RatDoor");
		break;
	default:
		typeName = STR("DoorType_CASE IS NOT IMPLEMENTED OR INVALID");
		Assert(false && "Case for that DoorType isn't implemented or invalid");
		break;
	}
	return typeName;
}

String LightType_ToString(LightType type)
{
	String typeName;
	switch (type)
	{
	case LightType_Directional:
		typeName = STR("Directional");
		break;
	case LightType_Point:
		typeName = STR("Point");
		break;
	case LightType_Spot:
		typeName = STR("Spot");
		break;
	default:
		typeName = STR("LightType_CASE IS NOT IMPLEMENTED OR INVALID");
		Assert(false && "Case for that LightType isn't implemented or invalid");
		break;
	}
	return typeName;
}

String RoomType_ToString(RoomType type)
{
	String typeName;
	switch (type)
	{
	case RoomType_None:
		typeName = STR("None");
		break;
	default:
		typeName = STR("RoomType_CASE IS NOT IMPLEMENTED OR INVALID");
		Assert(false && "Case for that RoomType isn't implemented or invalid");
		break;
	}
	return typeName;
}