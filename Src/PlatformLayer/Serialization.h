#pragma once

#include <Common.h>
#include "Entity.h"
#include "AI.h"

String SerializeEntity(EntityHandle entityHandle, Memory::Arena* arena); // TODO(nashik): only use the arenas passed here for the final result. Use temp arena internally.
Entity DeserializeEntity(String serializedEntity, Memory::Arena* arena);

String SerializeBehaviourTreeTemplate(BehaviourTreeTemplate* treeTemplate, Memory::Arena* arena);
bool DeserializeBehaviourTreeTemplate(String serialized, BehaviourTreeTemplate* allocatedTemplate);