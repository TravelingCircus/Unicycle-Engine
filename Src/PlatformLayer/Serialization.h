#pragma once
#include "CommonInclude.h"
#include "Entity.h"
#include "BehaviourTree.h"

// NOTE(yarik): LBP Serializer (https://handmade.network/p/29/swedish-cubes-for-unity/blog/p/2723-how_media_molecule_does_serialization)

typedef u32 SerializationVersion;
enum SerializationVersion_
{
	SV_Initial								= 0,
	SV_Added_Door_OffMeshConnections		= 1,
	SV_Changed_Assets_HandlesToIds			= 2,
	SV_Added_BT_RandomAndMoveNodes			= 3,
	SV_Added_Assets_MaterialSerialization	= 5,
	SV_Added_Interactions					= 6,
	SV_Added_DoorGFX						= 7,
	SV_Removed_DoorGFX						= 8,
	SV_Changed_BlackboardParameters			= 9,
	SV_Added_BT_InteractNodes				= 10,
	SV_Added_BT_TakeFindDropNodes			= 11,
	SV_Added_HoldingProps					= 12,
	SV_Added_Entity_PrefabId				= 13,
	SV_Moved_Entity_TypeField				= 14,
	SV_Added_Assets_PrefabSerialization		= 15,
	SV_Added_ADD_LOCAL						= 16,
	SV_Changed_Assets_SourcesToIsMutable	= 17,
	SV_Added_Lights							= 18,
	SV_Added_Lights_Position_Fields			= 19,
	SV_Changed_LightStruct					= 20,
	SV_Changed_Room_Representation			= 21,
	SV_Added_Door_TargetRooms				= 22,
	SV_Added_Room_Doors						= 23,
	SV_Added_Keys_And_DoorLooks				= 24,
	SV_Added_Door_InvertOpeningDirection	= 25,
	SV_Added_LightLayers					= 26,
	SV_Added_PuttingPropsIntoBoxes			= 27,

	// Do not change
	SV_LatestPlusOne,
	SV_Latest = SV_LatestPlusOne - 1
};

struct LBPSerializer
{
	SerializationVersion DataVersion;
	bool IsWriting;
	// TODO(yarik): Add Counter for validity checks?
	
	union
	{
		struct
		{
			u64 ReadingHeadOffset;
			String ReadingData;
		};

		struct
		{
			Arena* WritingArena;
			String WritingResult;
		};
	};
};

bool SerializeToFile(String filePath, Asset* asset, Arena* arena);
bool DeserializeFromMemory(String readingData, Asset* outAsset, Arena* arena);
bool DeserializeFromFile(String filePath, Asset* outAsset, Arena* arena);

bool SerializeToFile(String filePath, BehaviourTreeTemplate* treeTemplate, Arena* arena);
bool DeserializeFromMemory(String readingData, BehaviourTreeTemplate* outTreeTemplate, Arena* arena);
bool DeserializeFromFile(String filePath, BehaviourTreeTemplate* outTreeTemplate, Arena* arena);

bool SerializeToFile(String filePath, Entity* entity, Arena* arena);
bool DeserializeFromMemory(String readingData, Entity* outEntity, Arena* arena);
bool DeserializeFromFile(String filePath, Entity* outEntity, Arena* arena);

String SerializeConfig(Config* config, Arena* arena);
bool DeserializeConfig(String serialized, Config* outConfig, Arena* arena);