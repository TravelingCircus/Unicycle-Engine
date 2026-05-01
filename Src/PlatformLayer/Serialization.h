#pragma once

#include <Common.h>
#include "Entity.h"

String SerializeEntity(EntityHandle entityHandle, Memory::Arena* arena);
Entity DeserializeEntity(String serializedEntity, Memory::Arena* arena);