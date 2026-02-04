#include "imgui.h"
#include <SDL3/SDL.h>
#include "glm.hpp"

#include "Common.h"
#include "Rendering.h"

struct Application
{
	Memory::Arena* FrameArena;
};

struct Entity
{
	glm::vec3 Position;
};