#pragma once

#include <Common.h>
#include "Entity.h"
#include "AI.h"

// NOTE(yarik): LBP Serializer (https://handmade.network/p/29/swedish-cubes-for-unity/blog/p/2723-how_media_molecule_does_serialization)

typedef u32 SerializationVersion;
enum SerializationVersion_
{
	SV_Initial = 0,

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

bool SerializeToFile(Path filePath, BehaviourTreeTemplate* treeTemplate, Arena* arena);
bool DeserializeFromMemory(String readingData, BehaviourTreeTemplate* outTreeTemplate, Arena* arena);
bool DeserializeFromFile(Path filePath, BehaviourTreeTemplate* outTreeTemplate, Arena* arena);

bool SerializeToFile(Path filePath, Entity* entity, Arena* arena);
bool DeserializeFromMemory(String readingData, Entity* outEntity, Arena* arena);
bool DeserializeFromFile(Path filePath, Entity* outEntity, Arena* arena);


String SerializeEntity(EntityHandle entityHandle, Arena* arena); // TODO(nashik): only use the arenas passed here for the final result. Use temp arena internally.
Entity DeserializeEntity(String serializedEntity, Arena* arena);

String SerializeBehaviourTreeTemplate(BehaviourTreeTemplate* treeTemplate, Arena* arena);
bool DeserializeBehaviourTreeTemplate(String serialized, BehaviourTreeTemplate* allocatedTemplate);

String SerializeConfig(Config* config, Arena* arena);
bool DeserializeConfig(String serialized, Config* outConfig, Arena* arena);