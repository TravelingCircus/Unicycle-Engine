#pragma once
#include <reactphysics3d/reactphysics3d.h>
#include "Platform.h"
#include "glm.hpp"

#define PHYSICS_TIMESTEP_SECONDS 1.0f/60.0f

class PhysicsAllocator : public rp3d::MemoryAllocator
{
public:
	Memory::Page* PageAllocator = nullptr;

	void* allocate(size_t size) override;

	void release(void* pointer, size_t size) override;
};

void Physics_Init(Memory::Page* pageAllocator);

void Physics_Update(f32 deltaTimeSeconds);

void Physics_AddRigidbody(EntityId entityId);

void Physics_Teleport(EntityId entityId, glm::mat4x4* newTRS);