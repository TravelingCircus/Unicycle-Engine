#pragma once

#include <Common.h>
#include <Platform.h>
#include "Entity.h"

String SerializeEntity(Entity* entity, Memory::Arena* arena);
Entity DeserializeEntity(UniIO::Path filePath);