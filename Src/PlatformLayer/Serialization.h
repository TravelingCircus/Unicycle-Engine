#pragma once

#include <Common.h>
#include "Entity.h"
#include "AI.h"

String SerializeEntity(EntityHandle entityHandle, Arena* arena); // TODO(nashik): only use the arenas passed here for the final result. Use temp arena internally.
Entity DeserializeEntity(String serializedEntity, Arena* arena);

String SerializeBehaviourTreeTemplate(BehaviourTreeTemplate* treeTemplate, Arena* arena);
bool DeserializeBehaviourTreeTemplate(String serialized, BehaviourTreeTemplate* allocatedTemplate);

String SerializeConfig(Config* config, Arena* arena);
bool DeserializeConfig(String serialized, Config* outConfig, Arena* arena);