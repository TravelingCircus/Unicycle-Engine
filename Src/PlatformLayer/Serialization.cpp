#include "Serialization.h"
#include <SDL3/SDL_Log.h>
#include <SDL3/SDL_timer.h>

#define SERIALIZE_TYPE(_typeName) void Serialize(LBPSerializer* serializer, _typeName* datum)
#define SERIALIZE_END

#define SERIALIZE_PRIMITIVE_TYPE(_typeName) \
	SERIALIZE_TYPE(_typeName) \
	{ \
		if (serializer->IsWriting) \
		{ \
			*(ALLOC(serializer->WritingArena, _typeName, 1)) = *datum; \
			serializer->WritingResult.Size += sizeof(_typeName); \
		} \
		else \
		{ \
			*datum = *((_typeName*)(serializer->ReadingData.Data + serializer->ReadingHeadOffset)); \
			serializer->ReadingHeadOffset += sizeof(_typeName); \
		} \
	} \
	SERIALIZE_END

#define SERIALIZE_TYPE_INCLUDING_VERSION(_typeName) \
	bool SerializeIncludingVersion(LBPSerializer* serializer, _typeName* datum) \
	{ \
		if (serializer->IsWriting) \
		{ \
			serializer->DataVersion = SV_Latest; \
		} \
		\
		Serialize(serializer, &serializer->DataVersion); \
		\
		if (serializer->DataVersion > SV_Latest) \
		{ \
			return false; \
		} \
		else \
		{ \
			Serialize(serializer, datum); \
			return true; \
		}\
	} \
	SERIALIZE_END


#define DATA_VERSION_BETWEEN(_versionAdded, _versionRemoved) (serializer->DataVersion >= (_versionAdded) && serializer->DataVersion < (_versionRemoved))

#define ADD(_versionAdded, _fieldName) \
	if (serializer->DataVersion >= (_versionAdded)) \
	{ \
		Serialize(serializer, &(datum->_fieldName)); \
	}

#define ADD_LOCAL(_versionAdded, _type, _fieldName, _defaultValue) \
	_type _fieldName = _defaultValue; \
	if (serializer->DataVersion >= (_versionAdded)) \
	{ \
		Serialize(serializer, &(_fieldName)); \
	}

#define REM(_versionAdded, _versionRemoved, _type, _fieldName, _defaultValue) \
	_type _fieldName = _defaultValue; \
	if (DATA_VERSION_BETWEEN(_versionAdded, _versionRemoved)) \
	{ \
		Serialize(serializer, &(_fieldName)); \
	}


extern GameMemory g_GameMemory;

// TODO(nashik): add memory bound checks

SERIALIZE_PRIMITIVE_TYPE(u8)
SERIALIZE_PRIMITIVE_TYPE(i8)
SERIALIZE_PRIMITIVE_TYPE(u16)
SERIALIZE_PRIMITIVE_TYPE(i16)
SERIALIZE_PRIMITIVE_TYPE(u32)
SERIALIZE_PRIMITIVE_TYPE(i32)
SERIALIZE_PRIMITIVE_TYPE(u64)
SERIALIZE_PRIMITIVE_TYPE(i64)
SERIALIZE_PRIMITIVE_TYPE(f32)
SERIALIZE_PRIMITIVE_TYPE(f64)
SERIALIZE_PRIMITIVE_TYPE(bool)
SERIALIZE_PRIMITIVE_TYPE(glm::vec2)
SERIALIZE_PRIMITIVE_TYPE(glm::uvec2)
SERIALIZE_PRIMITIVE_TYPE(glm::vec3)
SERIALIZE_PRIMITIVE_TYPE(glm::uvec3)
SERIALIZE_PRIMITIVE_TYPE(glm::vec4)
SERIALIZE_PRIMITIVE_TYPE(glm::quat)
SERIALIZE_PRIMITIVE_TYPE(glm::mat4x4)
SERIALIZE_PRIMITIVE_TYPE(Transform)
SERIALIZE_PRIMITIVE_TYPE(Variant32)

SERIALIZE_TYPE(String)
{
	if (serializer->IsWriting)
	{
		u64* sizePtr = ALLOC(serializer->WritingArena, u64, 1);
		*sizePtr = datum->Size;

		serializer->WritingResult.Size += sizeof(u64);

		u8* charsPtr = ALLOC(serializer->WritingArena, u8, datum->Size);
		memcpy(charsPtr, datum->Data, datum->Size);

		serializer->WritingResult.Size += sizeof(u8) * datum->Size;
	}
	else
	{
		u64* sizePtr = (u64*)(serializer->ReadingData.Data + serializer->ReadingHeadOffset);
		datum->Size = *sizePtr;

		serializer->ReadingHeadOffset += sizeof(u64);

		u8* charsPtr = (u8*)(serializer->ReadingData.Data + serializer->ReadingHeadOffset);
		datum->Data = ALLOC(g_GameMemory.FrameArena, u8, datum->Size);
		memcpy(datum->Data, charsPtr, datum->Size);

		serializer->ReadingHeadOffset += sizeof(u8) * datum->Size;
	}
}
SERIALIZE_END


SERIALIZE_TYPE(AssetHandle)
{
	if (serializer->IsWriting)
	{
		Asset* asset = Assets_Get(*datum, AssetType_None);
		
		*(ALLOC(serializer->WritingArena, AssetId, 1)) = asset->Id;
		serializer->WritingResult.Size += sizeof(AssetId);
	}
	else
	{
		AssetId id = *((AssetId*)(serializer->ReadingData.Data + serializer->ReadingHeadOffset));
		serializer->ReadingHeadOffset += sizeof(AssetId);

		*datum = Assets_GetById(id, AssetType_None)->Handle;
	}
}
SERIALIZE_END


SERIALIZE_TYPE(Collider)
{
	ADD(SV_Initial, Type);

	ADD(SV_Initial, Center);

	switch (datum->Type)
	{
		case ColliderType_Box:
		{
			ADD(SV_Initial, Box.HalfSize);
		}
		break;

		case ColliderType_Sphere:
		{
			ADD(SV_Initial, Sphere.Radius);
		}
		break;
	}
}
SERIALIZE_END

#pragma region AI
SERIALIZE_TYPE(TemplateBlackboardVariable)
{
	ADD(SV_Added_BT_RandomAndMoveNodes, Name);
	ADD(SV_Added_BT_RandomAndMoveNodes, Type);
}
SERIALIZE_END

SERIALIZE_TYPE(AINode_Idle)
{
	ADD(SV_Initial, Duration);
}
SERIALIZE_END

SERIALIZE_TYPE(AINode_Random)
{
	ADD(SV_Added_BT_RandomAndMoveNodes, Variable);
	ADD(SV_Added_BT_RandomAndMoveNodes, OptionCount);
	for (u32 i = 0; i < datum->OptionCount; i++)
	{
		ADD(SV_Added_BT_RandomAndMoveNodes, Options[i]);
	}
}
SERIALIZE_END

SERIALIZE_TYPE(AINode_Move)
{
	ADD(SV_Added_BT_RandomAndMoveNodes, Speed);
	ADD(SV_Added_BT_RandomAndMoveNodes, Target);
}
SERIALIZE_END

SERIALIZE_TYPE(AINode_Interact)
{
	ADD(SV_Changed_BlackboardParameters, Target);

	ADD_LOCAL(SV_Added_ADD_LOCAL, u64, interactParamCount, INTERACT_PARAM_COUNT)
	for (u32 i = 0; i < interactParamCount; i++)
	{
		ADD(SV_Changed_BlackboardParameters, Params[i]);
	}

	ADD_LOCAL(SV_Added_ADD_LOCAL, u64, paramTypeCount, INTERACT_PARAM_COUNT)
	for (u32 i = 0; i < paramTypeCount; i++)
	{
		ADD(SV_Changed_BlackboardParameters, ParamTypes[i]);
	}
}
SERIALIZE_END

SERIALIZE_TYPE(AINode_Take)
{
	ADD(SV_Added_BT_TakeFindDropNodes, SourceVariable);
}
SERIALIZE_END

SERIALIZE_TYPE(AINode_Find)
{
	ADD(SV_Added_BT_TakeFindDropNodes, StoreVariable);
	ADD(SV_Added_BT_TakeFindDropNodes, EntityType);

	switch (datum->EntityType)
	{
		case EntityType_Prop:
		{
			ADD(SV_Added_BT_TakeFindDropNodes, Filters.Prop.Type);
		}break;

		default:
			break;
	}

	ADD(SV_Added_BT_TakeFindDropNodes, Range);
}
SERIALIZE_END

SERIALIZE_TYPE(AINode)
{
	ADD(SV_Initial, Type);

	ADD(SV_Initial, Index);
	ADD(SV_Initial, Parent);
	ADD(SV_Initial, NextSibling);
	ADD(SV_Initial, PrevSibling);
	ADD(SV_Initial, FirstChild);

	ADD(SV_Initial, Overridable);
	ADD(SV_Initial, EditorPosition);

	switch (datum->Type)
	{
		case AINodeType_Idle:
			ADD(SV_Initial, Data.Idle);
			break;
		
		case AINodeType_Random:
			ADD(SV_Added_BT_RandomAndMoveNodes, Data.Random);
			break;

		case AINodeType_Move:
			ADD(SV_Added_BT_RandomAndMoveNodes, Data.Move);
			break;

		case AINodeType_Interact:
			ADD(SV_Added_BT_InteractNodes, Data.Interact);
			break;

		case AINodeType_Take:
			ADD(SV_Added_BT_TakeFindDropNodes, Data.Take);
			break;

		case AINodeType_Find:
			ADD(SV_Added_BT_TakeFindDropNodes, Data.Find);
			break;
	}
}
SERIALIZE_END


SERIALIZE_TYPE(BehaviourTreeTemplate)
{
	ADD(SV_Initial, Id);
	ADD(SV_Initial, Name);
	ADD(SV_Initial, FurthermostNodeIndex);
		
	// NOTE(yarik): Includes Invalid and Root AI Nodes
	ADD(SV_Initial, NodeCount);

	// NOTE(yarik): Includes Invalid and Root AI Nodes
	for (i32 i = 0; i <= datum->FurthermostNodeIndex; i++)
	{
		ADD(SV_Initial, Nodes[i]);
	}

	ADD_LOCAL(SV_Added_ADD_LOCAL, u64, optionCount, AINode_Random_MAX_OPTION_COUNT)
	for (u32 i = 0; i < optionCount; i++)
	{
		ADD(SV_Added_BT_RandomAndMoveNodes, Blackboard[i]);
	}
}
SERIALIZE_END

SERIALIZE_TYPE_INCLUDING_VERSION(BehaviourTreeTemplate)

SERIALIZE_TYPE(BehaviourTree)
{
	ADD(SV_Added_BT_RandomAndMoveNodes, TemplateId);

	ADD_LOCAL(SV_Added_ADD_LOCAL, u64, varCount, BLACKBOARD_MAX_VARIABLES)
	for (u32 i = 0; i < varCount; i++)
	{
		ADD(SV_Added_BT_RandomAndMoveNodes, Blackboard[i]);
	}
}
SERIALIZE_END
#pragma endregion

SERIALIZE_TYPE(Light)
{
	// OLD
	{
		REM(SV_Added_Lights, SV_Changed_LightStruct, u32, Type, 0);
		REM(SV_Added_Lights, SV_Changed_LightStruct, glm::vec3, Color, glm::vec3(0));
		REM(SV_Added_Lights, SV_Changed_LightStruct, f32, Intensity, 0);

		REM(SV_Added_Lights_Position_Fields, SV_Changed_LightStruct, glm::quat, Orientation, glm::identity<glm::quat>());
		 
		switch (datum->Type) 
		{
		case LightType_Point:
		{
			REM(SV_Added_Lights_Position_Fields, SV_Changed_LightStruct, glm::vec3, Position, glm::vec3(0));
			REM(SV_Added_Lights, SV_Changed_LightStruct, f32, Radius, 0);
		}
		break;

		default: break;
		}
	}
	 
	ADD(SV_Changed_LightStruct, Type);
	ADD(SV_Changed_LightStruct, Radius);
	ADD(SV_Changed_LightStruct, InnerAngle);
	ADD(SV_Changed_LightStruct, OuterAngle);
	ADD(SV_Changed_LightStruct, Position);
	ADD(SV_Changed_LightStruct, Direction);
	ADD(SV_Changed_LightStruct, Color);

	ADD(SV_Added_LightLayers, Layers);
}
SERIALIZE_END

SERIALIZE_TYPE(Entity)
{
	ADD(SV_Initial, Handle);
	REM(SV_Initial, SV_Moved_Entity_TypeField, EntityType, Type, 0);
	REM(SV_Initial, SV_Moved_Entity_TypeField, EntityFlags, Flags, 0);
	REM(SV_Added_Entity_PrefabId, SV_Moved_Entity_TypeField, AssetId, PrefabId, 0);
	
	ADD(SV_Initial, Name);
	
	ADD(SV_Initial, Parent);
	ADD(SV_Initial, FirstChild);
	ADD(SV_Initial, PrevSibling);
	ADD(SV_Initial, NextSibling);

	ADD(SV_Moved_Entity_TypeField, Type);
	ADD(SV_Moved_Entity_TypeField, Flags);
	ADD(SV_Moved_Entity_TypeField, PrefabId);

	ADD(SV_Initial, Enabled);

	ADD(SV_Initial, Transform);
	datum->WorldTRS = glm::identity<glm::mat4x4>();
	datum->WorldLossyScale = glm::vec3(1.0f);

	ADD(SV_Initial, Components);

	if (DATA_VERSION_BETWEEN(SV_Initial, SV_Changed_Assets_HandlesToIds))
	{
		REM(SV_Initial, SV_Changed_Assets_HandlesToIds, u32, GraphicsModel, 0);
		datum->Graphics.Model = GraphicsModel;

		ADD(SV_Initial, Graphics.MaterialsCount);
		for (i32 i = 0; i < datum->Graphics.MaterialsCount; i++)
		{
			REM(SV_Initial, SV_Changed_Assets_HandlesToIds, u32, GraphicsMaterial, 0);
			datum->Graphics.Materials[i] = GraphicsMaterial;
		}
	}

	if (DATA_VERSION_BETWEEN(SV_Changed_Assets_HandlesToIds, SV_LatestPlusOne))
	{
		ADD(SV_Changed_Assets_HandlesToIds, Graphics.Model);
		
		ADD(SV_Initial, Graphics.MaterialsCount);
		for (i32 i = 0; i < datum->Graphics.MaterialsCount; i++)
		{
			ADD(SV_Changed_Assets_HandlesToIds, Graphics.Materials[i]);
		}

		ADD(SV_Added_LightLayers, Graphics.LightLayers);
	}

	ADD(SV_Initial, Rigidbody.BodyType);
	ADD(SV_Initial, Rigidbody.Collider);

	ADD(SV_Initial, AI.IsActive);
	ADD(SV_Added_BT_RandomAndMoveNodes, AI.BehaviourTree);
	ADD(SV_Initial, AI.NodeOverridesCount);
	for (i32 i = 0; i < datum->AI.NodeOverridesCount; i++)
	{
		ADD(SV_Initial, AI.NodeOverrides[i]);
	}

	switch (datum->Type)
	{
		case EntityType_Door:
		{
			ADD(SV_Initial, Data.Door.Type);

			ADD(SV_Added_Door_OffMeshConnections, Data.Door.PointsRadius);
			ADD(SV_Added_Door_OffMeshConnections, Data.Door.OffMeshLinkA);
			ADD(SV_Added_Door_OffMeshConnections, Data.Door.OffMeshLinkB);

			ADD(SV_Added_Door_TargetRooms, Data.Door.RoomA);
			ADD(SV_Added_Door_TargetRooms, Data.Door.RoomB);
			
			ADD(SV_Added_Door_OffMeshConnections, Data.Door.ConnectionDirection);

			REM(SV_Added_DoorGFX, SV_Removed_DoorGFX, EntityHandle, GFX, ENTITY_NIL_HANDLE);

			ADD(SV_Added_Keys_And_DoorLooks, Data.Door.IsLocked);
			ADD(SV_Added_Keys_And_DoorLooks, Data.Door.LockHandle);

			ADD(SV_Added_Door_InvertOpeningDirection, Data.Door.InvertDoorOpeningDirection);
		}
		break;

		case EntityType_Room:
		{
			ADD(SV_Initial, Data.Room.Type);

			ADD(SV_Added_Room_Doors, Data.Room.DoorsCount);
			for (i32 i = 0; i < datum->Data.Room.DoorsCount; i++)
			{
				ADD(SV_Added_Room_Doors, Data.Room.Doors[i]);
			}

			ADD(SV_Initial, Data.Room.VerticesCount);
			for (i32 i = 0; i < datum->Data.Room.VerticesCount; i++)
			{
				REM(SV_Initial, SV_Changed_Room_Representation, glm::vec3, position3, glm::vec3(0));
				ADD(SV_Changed_Room_Representation, Data.Room.Vertices[i]);
			}

			ADD(SV_Changed_Room_Representation, Data.Room.Triangulated);
			for (i32 i = 0; i < datum->Data.Room.VerticesCount-2; i++)
			{
				ADD(SV_Changed_Room_Representation, Data.Room.Triangles[i]);
			}
		}
		break;

		case EntityType_Interact:
		{
			ADD(SV_Added_Interactions, Data.Interact.Type);

			ADD_LOCAL(SV_Added_ADD_LOCAL, u64, paramCount, INTERACT_PARAM_COUNT)
			for (i32 i = 0; i < paramCount; i++)
			{
				ADD(SV_Added_Interactions, Data.Interact.ParamsStatic[i]);
			}
		}
		break;

		case EntityType_Prop:
		{
			ADD(SV_Added_BT_TakeFindDropNodes, Data.Prop.Type);

			switch (datum->Data.Prop.Type)
			{
				case PropType_CardboardBox:
				{
					ADD(SV_Added_PuttingPropsIntoBoxes, Data.Prop.CardboardBox.ContainedProp);
				}
				break;

				case PropType_Key:
				{
					ADD(SV_Added_Keys_And_DoorLooks, Data.Prop.Key.TargetDoor);
				}
				break;
			}
		}
		break;

		case EntityType_Light:
		{
			ADD(SV_Added_Lights, Data.Light);
		}
		break;
	}
	
	ADD(SV_Initial, Alive);
	ADD(SV_Added_HoldingProps, HeldProp);
}
SERIALIZE_END

SERIALIZE_TYPE_INCLUDING_VERSION(Entity)


SERIALIZE_TYPE(Material)
{
	ADD(SV_Added_Assets_MaterialSerialization, Albedo);
	ADD(SV_Added_Assets_MaterialSerialization, NormalMap);
	ADD(SV_Added_Assets_MaterialSerialization, DetailMap);
	ADD(SV_Added_Assets_MaterialSerialization, ShaderType);
	ADD(SV_Added_Assets_MaterialSerialization, Colour);
	ADD(SV_Added_Assets_MaterialSerialization, IsOpaque);
}
SERIALIZE_END

SERIALIZE_TYPE(Prefab)
{
	u32 writingEntityCount = 0;

	if (serializer->IsWriting)
	{
		writingEntityCount = Prefab_CountEntities(datum->RootHandle);
	}
	ADD_LOCAL(SV_Added_Assets_PrefabSerialization, u32, entityCount, writingEntityCount);
	
	Entity* entities = ALLOC(g_GameMemory.FrameArena, Entity, entityCount);
	MemoryZero(entities, sizeof(Entity) * entityCount);

	if (serializer->IsWriting)
	{
		HashMap* prefabHandlesToLocalIndices = HashMap_Create(g_GameMemory.FrameArena);
		HashMap_Add_U32_U32(prefabHandlesToLocalIndices, PREFAB_NIL_HANDLE, entityCount);

		// Convert entities[X].Handles to local indices
		PrefabIterator iterator = Prefab_Iterator(datum->RootHandle);
		u32 i = 0;
		do
		{
			entities[i] = *iterator.Current;

			HashMap_Add_U32_U32(prefabHandlesToLocalIndices, entities[i].Handle, i);
			entities[i].Handle = i;

			i++;
		} while (Prefab_IteratorNext(&iterator));

		// Convert entities[X] hierarchy references from handles to local indices
		for (u32 i = 0; i < entityCount; i++)
		{
			entities[i].Parent = HashMap_Get_U32(prefabHandlesToLocalIndices, entities[i].Parent);
			entities[i].FirstChild = HashMap_Get_U32(prefabHandlesToLocalIndices, entities[i].FirstChild);
			entities[i].PrevSibling = HashMap_Get_U32(prefabHandlesToLocalIndices, entities[i].PrevSibling);
			entities[i].NextSibling = HashMap_Get_U32(prefabHandlesToLocalIndices, entities[i].NextSibling);
		}
	}

	PrefabHandle* localIndicesToPrefabHandles = ALLOC(g_GameMemory.FrameArena, PrefabHandle, entityCount+1);
	localIndicesToPrefabHandles[entityCount] = PREFAB_NIL_HANDLE;

	for (u32 i = 0; i < entityCount; i++)
	{
		ADD_LOCAL(SV_Added_Assets_PrefabSerialization, Entity, entity, entities[i]);
		entities[i] = entity;

		if (!serializer->IsWriting)
		{
			localIndicesToPrefabHandles[i] = Prefab_AddEmpty();
		}
	}

	if (!serializer->IsWriting)
	{
		// Handle translation
		for (u32 i = 0; i < entityCount; i++)
		{
			entities[i].Handle = localIndicesToPrefabHandles[entities[i].Handle];
			entities[i].Parent = localIndicesToPrefabHandles[entities[i].Parent];
			entities[i].FirstChild = localIndicesToPrefabHandles[entities[i].FirstChild];
			entities[i].PrevSibling = localIndicesToPrefabHandles[entities[i].PrevSibling];
			entities[i].NextSibling = localIndicesToPrefabHandles[entities[i].NextSibling];

			PrefabHandle prefabHandle = localIndicesToPrefabHandles[i];
			Entity* prefab = Prefab_Get(prefabHandle);
			*prefab = entities[i];
		}

		datum->RootHandle = entities[0].Handle;
	}
}
SERIALIZE_END

SERIALIZE_TYPE(Asset)
{
	ADD(SV_Added_Assets_MaterialSerialization, Type);
	ADD(SV_Added_Assets_MaterialSerialization, Id);
	ADD(SV_Added_Assets_MaterialSerialization, Name);
	ADD(SV_Added_Assets_MaterialSerialization, FilePath);
	REM(SV_Added_Assets_MaterialSerialization, SV_Changed_Assets_SourcesToIsMutable, u32, assetSource, 0);
	ADD(SV_Changed_Assets_SourcesToIsMutable, IsMutable);
	ADD(SV_Added_Assets_MaterialSerialization, IsEngineAsset);

	switch (datum->Type)
	{
	case AssetType_Material:
	{
		ADD(SV_Added_Assets_MaterialSerialization, Material);
	}
	break;

	case AssetType_Prefab:
	{
		ADD(SV_Added_Assets_PrefabSerialization, Prefab);
	}
	break;

	default:
		Assert(false && "Serialization for this AssetType isn't implemented");
		break;
	}
}
SERIALIZE_END

SERIALIZE_TYPE_INCLUDING_VERSION(Asset)

bool SerializeToFile(String filePath, Asset* asset, Arena* arena)
{
	Arena* tempArena = g_GameMemory.SerializationArena;
	Marker marker = Arena_Marker(tempArena);

	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = true;
	serializer.WritingArena = tempArena;
	serializer.WritingResult.Data = marker;

	if (!SerializeIncludingVersion(&serializer, asset))
	{
		Assert(false && "Sanity check");
		return false;
	}

	String serialized = serializer.WritingResult;
	bool success = File_Write(filePath, serialized);

	Arena_Free(serializer.WritingArena, marker);

	return success;
}

bool DeserializeFromMemory(String readingData, Asset* outAsset, Arena* arena)
{
	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = false;
	serializer.ReadingData = readingData;
	serializer.ReadingHeadOffset = 0;

	bool success = SerializeIncludingVersion(&serializer, outAsset);
	
	if (success)
	{
		outAsset->Name = Str_Copy(outAsset->Name, arena);
		outAsset->FilePath = Str_Copy(outAsset->FilePath, arena);
	}
	else
	{
		*outAsset = *Assets_Get(ASSET_NIL_HANDLE, AssetType_None);
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Trying to serialize FUTURE version of Asset here.\n"
			"Latest Version: %u. Serialized version: %u",
			SV_Latest, serializer.DataVersion);
	}

	return success;
}

bool DeserializeFromFile(String filePath, Asset* outAsset, Arena* arena)
{
	Arena* tempArena = g_GameMemory.SerializationArena;
	Marker marker = Arena_Marker(tempArena);

	String readingData = File_Read(filePath, tempArena);

	if (readingData.Size < 1)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Tried to deserialize empty Asset file.\n"
			"File Path: " STR_FMT,
			STR_ARG(filePath));
		
		*outAsset = *Assets_Get(ASSET_NIL_HANDLE, AssetType_None);

		Arena_Free(tempArena, marker);
		return false;
	}

	bool success = DeserializeFromMemory(readingData, outAsset, arena);
	if (!success)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Failed Asset File Path: " STR_FMT,
			STR_ARG(filePath));
	}

	Arena_Free(tempArena, marker);

	return success;
}


bool SerializeToFile(String filePath, BehaviourTreeTemplate* treeTemplate, Arena* arena)
{
	Arena* tempArena = g_GameMemory.SerializationArena;
	Marker marker = Arena_Marker(tempArena);

	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = true;
	serializer.WritingArena = tempArena;
	serializer.WritingResult.Data = marker;

	if (!SerializeIncludingVersion(&serializer, treeTemplate))
	{
		Assert(false && "Sanity check");
		return false;
	}

	String serialized = serializer.WritingResult;
	bool success = File_Write(filePath, serialized);

	Arena_Free(serializer.WritingArena, marker);

	return success;
}

bool DeserializeFromMemory(String readingData, BehaviourTreeTemplate* outTreeTemplate, Arena* arena)
{
	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = false;
	serializer.ReadingData = readingData;
	serializer.ReadingHeadOffset = 0;

	bool success = SerializeIncludingVersion(&serializer, outTreeTemplate);
	
	if (success)
	{
		outTreeTemplate->Name = Str_Copy(outTreeTemplate->Name, arena);
		for (u32 i = 0; i < BLACKBOARD_MAX_VARIABLES; i++)
		{
			outTreeTemplate->Blackboard[i].Name = Str_Copy(outTreeTemplate->Blackboard[i].Name, arena);
		}
	}
	else
	{
		*outTreeTemplate = BehaviourTreeTemplate{};
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Trying to serialize FUTURE version of TreeTemplate here.\n"
			"Latest Version: %u. Serialized version: %u",
			SV_Latest, serializer.DataVersion);
	}

	return success;
}

bool DeserializeFromFile(String filePath, BehaviourTreeTemplate* outTreeTemplate, Arena* arena)
{
	Arena* tempArena = g_GameMemory.SerializationArena;
	Marker marker = Arena_Marker(tempArena);

	String readingData = File_Read(filePath, tempArena);

	if (readingData.Size < 1)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Tried to deserialize empty TreeTemplate file.\n"
			"File Path: " STR_FMT,
			STR_ARG(filePath));
		
		*outTreeTemplate = BehaviourTreeTemplate{};

		Arena_Free(tempArena, marker);
		return false;
	}

	bool success = DeserializeFromMemory(readingData, outTreeTemplate, arena);
	if (!success)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Failed TreeTemplate File Path: " STR_FMT,
			STR_ARG(filePath));
	}

	Arena_Free(tempArena, marker);

	return success;
}


bool SerializeToFile(String filePath, Entity* entity, Arena* arena)
{
	Arena* tempArena = g_GameMemory.SerializationArena;
	Marker marker = Arena_Marker(tempArena);

	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = true;
	serializer.WritingArena = tempArena;
	serializer.WritingResult.Data = marker;

	if (!SerializeIncludingVersion(&serializer, entity))
	{
		Assert(false && "Sanity check");
		return false;
	}

	String serialized = serializer.WritingResult;
	bool success = File_Write(filePath, serialized);

	Arena_Free(serializer.WritingArena, marker);

	return success;
}

bool DeserializeFromMemory(String readingData, Entity* outEntity, Arena* arena)
{
	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = false;
	serializer.ReadingData = readingData;
	serializer.ReadingHeadOffset = 0;

	bool success = SerializeIncludingVersion(&serializer, outEntity);
	
	if (success)
	{
		outEntity->Name = Str_Copy(outEntity->Name, arena);
	}
	else
	{
		*outEntity = Entity{};
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Trying to serialize FUTURE version of Entity here.\n"
			"Latest Version: %u. Serialized version: %u",
			SV_Latest, serializer.DataVersion);
	}

	return success;
}

bool DeserializeFromFile(String filePath, Entity* outEntity, Arena* arena)
{
	Arena* tempArena = g_GameMemory.SerializationArena;
	Marker marker = Arena_Marker(tempArena);

	String readingData = File_Read(filePath, tempArena);
	if (readingData.Size < 1)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Tried to deserialize empty Entity file.\n"
			"File Path: " STR_FMT,
			STR_ARG(filePath));

		*outEntity = Entity{};

		Arena_Free(tempArena, marker);
		return false;
	}

	bool success = DeserializeFromMemory(readingData, outEntity, arena);
	if (!success)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Failed TreeTemplate File Path: " STR_FMT,
			STR_ARG(filePath));
	}

	Arena_Free(tempArena, marker);

	return success;
}

#pragma region Serialization
struct SerializedLine
{
	String Label;
	String Content;
	String Comment;
	SerializedLine* Next;
};

struct SerializationState
{
	SerializedLine* FirstLine;
	SerializedLine* LastLine;
	Arena* Arena;
};

static NumberToHexFlags s_NumToHexFlags = NumberToHexFlags_PrependPrefix | NumberToHexFlags_CapitalHexes;

SerializedLine* WriteLine(SerializationState* state, const char* label, String value, String comment)
{
	SerializedLine* line = ALLOC(state->Arena, SerializedLine, 1);
	*line = SerializedLine{};
	line->Label = label != nullptr ? Str_Copy(Str_FromCStr(label), state->Arena) : String{};
	line->Content = value;
	line->Comment = comment;
	line->Next = nullptr;

	if (state->FirstLine == nullptr)
	{
		state->FirstLine = line;
		state->LastLine = line;
	}
	else
	{
		state->LastLine->Next = line;
		state->LastLine = line;
	}

	return line;
}

SerializedLine* WriteLine_Empty(SerializationState* state)
{
	return WriteLine(state, nullptr, String{}, String{});
}

SerializedLine* WriteLine_U64(SerializationState* state, const char* label, u64 value)
{
	// Content: "hex"
	String content = Str_FromU64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "uint"
	String comment = Str_FromU64(value, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_I64(SerializationState* state, const char* label, i64 value)
{
	// Content: "hex"
	String content = Str_FromI64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "int"
	String comment = Str_FromI64(value, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_F32(SerializationState* state, const char* label, f32 value)
{
	// Content: "hex"
	String content = Str_FromF32ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "float"
	String comment = Str_FromF32(value, 6, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_F64(SerializationState* state, const char* label, f64 value)
{
	// Content: "hex"
	String content = Str_FromF64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "double"
	String comment = Str_FromF64(value, 6, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_Bool(SerializationState* state, const char* label, bool value)
{
	// Content: "true/false"
	String content = value
		? Str_Copy(STR("true"), state->Arena)
		: Str_Copy(STR("false"), state->Arena);

	// Comment: Empty
	String comment = String{};

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_String(SerializationState* state, const char* label, String value)
{
	// Content: "String"
	String content = Str_Copy(value, state->Arena);

	// Comment: Empty
	String comment = String{};

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_Vector3(SerializationState* state, const char* label, glm::vec3 value)
{
	// Content: "[ hex hex hex ]"
	String content = Str_Copy(STR("[ "), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.z, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; char* contentEnding = ALLOC(state->Arena, char, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float ]"
	String comment = Str_Copy(STR("[ "), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.z, 6, state->Arena).Size;
	comment.Size += 2; char* commentEnding = ALLOC(state->Arena, char, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_Vector2(SerializationState* state, const char* label, glm::vec2 value)
{
	// Content: "[ hex hex hex ]"
	String content = Str_Copy(STR("[ "), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; char* contentEnding = ALLOC(state->Arena, char, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float ]"
	String comment = Str_Copy(STR("[ "), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 2; char* commentEnding = ALLOC(state->Arena, char, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_Quaternion(SerializationState* state, const char* label, glm::quat value)
{
	// Content: "[ hex hex hex hex ]"
	String content = Str_Copy(STR("[ "), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.z, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.w, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; char* contentEnding = ALLOC(state->Arena, char, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float float ]"
	String comment = Str_Copy(STR("[ "), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.z, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.w, 6, state->Arena).Size;
	comment.Size += 2; char* commentEnding = ALLOC(state->Arena, char, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_U32Array(SerializationState* state, const char* label, u32* array, u64 arraySize)
{
	// Content: "[ hex ... hex ]"
	String content = Str_Copy(STR("[ "), state->Arena);
	for (i32 i = 0; i < arraySize; i++)
	{
		content.Size += Str_FromU64ToHex(array[i], s_NumToHexFlags, state->Arena).Size;
		content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	}
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ']';

	// Comment: "[ u32 ... u32 ]"
	String comment = Str_Copy(STR("[ "), state->Arena);
	for (i32 i = 0; i < arraySize; i++)
	{
		comment.Size += Str_FromU64(array[i], state->Arena).Size;
		comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	}
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
String Serialization_Bake(SerializationState* state)
{
	String result = String{};
	for (SerializedLine* line = state->FirstLine;
		line != nullptr;
		line = line->Next)
	{
		if (line->Label.Size > 0)
		{
			result = Str_Concat(result, line->Label, state->Arena);
			result = Str_Concat(result, STR(" : "), state->Arena);
			result = Str_Concat(result, line->Content, state->Arena);

			if (line->Comment.Size > 0)
			{
				result = Str_Concat(result, STR(" | "), state->Arena);
				result = Str_Concat(result, line->Comment, state->Arena);
			}
		}

		result = Str_Concat(result, STR("\r\n"), state->Arena);
	}

	return result;
}
#pragma endregion

#pragma region Deserialization
struct DeserializationState
{
	String Serialized;
	u32 NextLineOffset;
	Arena* Arena;
};

SerializedLine ReadLine(DeserializationState* state, bool skipEmptyLines = true)
{
	// Line: "LABEL : CONTENT | COMMENT\r\n"
	SerializedLine line = SerializedLine{};
	line.Label = String{};
	line.Content = String{};
	line.Comment = String{};

	do
	{
		u32 labelContentDelimeterIndex = 0;
		u32 contentCommentDelimeterIndex = 0;
		for (u32 i = state->NextLineOffset; i < state->Serialized.Size; i++)
		{
			char character = state->Serialized.Data[i];

			if (character == '\n') // Unix/Linux LF
			{
				state->NextLineOffset = i + 1;
				break;
			}
			else if (character == '\r') // Windows CRLF
			{
				char nextCharacter = state->Serialized.Data[i + 1];
				Assert(nextCharacter == '\n' && "Invalid line ending. Should be LF or CRLF");

				state->NextLineOffset = i + 2;
				break;
			}
			else if (character == ':' && labelContentDelimeterIndex == 0)
			{
				labelContentDelimeterIndex = i;
			}
			else if (character == '|')
			{
				contentCommentDelimeterIndex = i;
			}
			else
			{
				if (labelContentDelimeterIndex == 0) // Process Label
				{
					// NOTE(yarik): Label should not have any spaces
					if (character != ' ')
					{
						if (line.Label.Data == nullptr)
						{
							line.Label.Data = &state->Serialized.Data[state->NextLineOffset];
							line.Label.Size = 1;
						}
						else
						{
							line.Label.Size++;
						}
					}
				}
				else
				{
					if (contentCommentDelimeterIndex == 0) // Process Content
					{
						// " hex|"
						// ...
						// " hex |"
						// " [ hex ... hex ]|"
						// ...
						// " [ hex ... hex ] |"

						if (line.Content.Data == nullptr) // Searching for first character of Content
						{
							if (character != ' ')
							{
								line.Content.Data = &state->Serialized.Data[i];
								line.Content.Size = 1;
							}
						}
						else
						{
							line.Content.Size++;
						}
					}
					else // Process Comment
					{
						// " num|"
						// ...
						// " num |"
						// " [ num ... num ]|"
						// ...
						// " [ num ... num ] |"

						if (line.Comment.Data == nullptr) // Searching for first character of Comment
						{
							if (character != ' ')
							{
								line.Comment.Data = &state->Serialized.Data[i];
								line.Comment.Size = 1;
							}
						}
						else
						{
							line.Comment.Size++;
						}
					}
				}
			}
		}
	} while (skipEmptyLines && line.Label.Size == 0);

	if (line.Label.Size > 0)
	{
		Assert(line.Label.Data != nullptr && line.Label.Size > 0 && "Parsing invalid serialized line");
		Assert(line.Content.Data != nullptr && line.Content.Size > 0 && "Parsing invalid serialized line");
	}
	else
	{
		Assert(!skipEmptyLines && "Sanity check");
		Assert(line.Label.Data == nullptr && line.Label.Size == 0 && "Parsing invalid serialized line");
		Assert(line.Content.Data == nullptr && line.Content.Size == 0 && "Parsing invalid serialized line");
		Assert(line.Comment.Data == nullptr && line.Comment.Size == 0 && "Parsing invalid serialized line");
	}

	// Trim spaces from the end of the Content
	for (i32 i = line.Content.Size - 1; i >= 0; i--)
	{
		char character = line.Content.Data[i];
		if (character == ' ')
		{
			line.Content.Size--;
		}
		else
		{
			break;
		}
	}

	// Trim spaces from the end of the Comment
	for (i32 i = line.Comment.Size-1; i >= 0; i--)
	{
		char character = line.Content.Data[i];
		if (character == ' ')
		{
			line.Comment.Size--;
		}
		else
		{
			break;
		}
	}

	return line;
}

u64 ReadLine_U64(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToU64FromHex(line.Content);
}

i64 ReadLine_I64(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToI64FromHex(line.Content);
}

f32 ReadLine_F32(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToF32FromHex(line.Content);
}

f64 ReadLine_F64(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToF64FromHex(line.Content);
}

bool ReadLine_Bool(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	bool value = false;
	if (Str_Compare(line.Content, STR("true")) == 0)
	{
		value = true;
	}
	else if (Str_Compare(line.Content, STR("false")) == 0)
	{
		value = false;
	}
	else
	{
		SDL_Log("Bool value is invalid at %llu position", state->NextLineOffset);
		value = false;
	}

	return value;
}

String ReadLine_String(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return line.Content;
}

glm::vec3 ReadLine_Vector3(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);
	
	// Vector3 Line Content: "[ hex hex hex ]"
	glm::vec3 value = glm::vec3(0.0f, 0.0f, 0.0f);
	f32* valueAsF32Array = (f32*)&value;

	u32 vectorElementIndex = 0;
	String vectorElement = String{};
	bool parsingVectorElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Data[i];
		
		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingVectorElement)
			{
				parsingVectorElement = false;

				valueAsF32Array[vectorElementIndex++] = Str_ToF32FromHex(vectorElement);
				vectorElement = String{};
			}
		}
		else
		{
			if (!parsingVectorElement)
			{
				parsingVectorElement = true;

				vectorElement = Str(&line.Content.Data[i], 1);
			}
			else
			{
				vectorElement.Size++;
			}
		}
	}

	return value;
}

glm::vec2 ReadLine_Vector2(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	// Vector2 Line Content: "[ hex hex ]"
	glm::vec2 value = glm::vec2(0.0f, 0.0f);
	f32* valueAsF32Array = (f32*)&value;

	u32 vectorElementIndex = 0;
	String vectorElement = String{};
	bool parsingVectorElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Data[i];

		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingVectorElement)
			{
				parsingVectorElement = false;

				valueAsF32Array[vectorElementIndex++] = Str_ToF32FromHex(vectorElement);
				vectorElement = String{};
			}
		}
		else
		{
			if (!parsingVectorElement)
			{
				parsingVectorElement = true;

				vectorElement = Str(&line.Content.Data[i], 1);
			}
			else
			{
				vectorElement.Size++;
			}
		}
	}

	return value;
}

glm::quat ReadLine_Quaternion(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	// Quaternion Line Content: "[ hex hex hex hex ]"
	glm::quat value = glm::quat(0.0f, 0.0f, 0.0f, 0.0f);
	f32* valueAsF32Array = (f32*)&value;

	u32 vectorElementIndex = 0;
	String vectorElement = String{};
	bool parsingVectorElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Data[i];

		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingVectorElement)
			{
				parsingVectorElement = false;

				valueAsF32Array[vectorElementIndex++] = Str_ToF32FromHex(vectorElement);
				vectorElement = String{};
			}
		}
		else
		{
			if (!parsingVectorElement)
			{
				parsingVectorElement = true;

				vectorElement = Str(&line.Content.Data[i], 1);
			}
			else
			{
				vectorElement.Size++;
			}
		}
	}

	return value;
}

void ReadLine_U32Array(DeserializationState* state, const char* expectedLabel, u32* array, u32 elementCount)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);
	
	//Array Line Content: "[ hex ... hex ]"
	u32 arrayElementIndex = 0;
	String arrayElement = String{};
	bool parsingArrayElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Data[i];

		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingArrayElement)
			{
				parsingArrayElement = false;

				array[arrayElementIndex++] = (u32)Str_ToU64FromHex(arrayElement);
				arrayElement = String{};
			}
		}
		else
		{
			if (!parsingArrayElement)
			{
				parsingArrayElement = true;

				arrayElement = Str(&line.Content.Data[i], 1);
			}
			else
			{
				arrayElement.Size++;
			}
		}
	}
}
#pragma endregion

#pragma region Config
String SerializeConfig(Config* config, Arena* arena)
{
	SerializationState state = SerializationState{};
	state.Arena = g_GameMemory.FrameArena;

	WriteLine_U64(&state, "VERSION", CONFIG_VERSION);
	WriteLine_Vector2(&state, "WINDOW_SIZE", config->WindowSize);
	WriteLine_String(&state, "DATA_PATH", config->DataPath);
	WriteLine_String(&state, "LLM_PATH", config->LLMPath);
	WriteLine_U64(&state, "LLM_MODEL_TYPE", (u64)config->LLMModelType);

	return Str_Copy(Serialization_Bake(&state), arena);
}

bool DeserializeConfig(String serialized, Config* outConfig, Arena* arena)
{
	DeserializationState state{};
	state.Serialized = serialized;
	state.NextLineOffset = 0;
	state.Arena = g_GameMemory.FrameArena;

	u64 version = ReadLine_U64(&state, "VERSION");
	if (version != CONFIG_VERSION)
	{
		SDL_Log("Serialized config version doesn't match up with actual version");
		return false;
	}

	outConfig->WindowSize = ReadLine_Vector2(&state, "WINDOW_SIZE");
	outConfig->DataPath = Str_Copy(ReadLine_String(&state, "DATA_PATH"), arena);
	outConfig->LLMPath = Str_Copy(ReadLine_String(&state, "LLM_PATH"), arena);
	outConfig->LLMModelType = ReadLine_U64(&state, "LLM_MODEL_TYPE");

	return true;
}
#pragma endregion