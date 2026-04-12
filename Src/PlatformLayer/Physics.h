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

struct RaycastHit
{
    glm::vec3 Position;
    EntityHandle Entity;
    f32 RayFraction;
};

class UnorderedRaycastCallback : public rp3d::RaycastCallback
{
public:
    RaycastHit* Buffer;
    u32 Capacity;
    u32 HitCount;

    virtual rp3d::decimal notifyRaycastHit(const rp3d::RaycastInfo& info);
};

void Physics_Init(Memory::Page* pageAllocator);

void Physics_Update(f32 deltaTimeSeconds);

void Physics_AddRigidbody(EntityHandle entityId, rp3d::BodyType bodyType);

void Physics_Teleport(EntityHandle entityId, glm::mat4x4* newTRS);

u32 Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range, RaycastHit* buffer, u32 capacity, bool sorted);
RaycastHit Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range);

void Physics_SetVelocity(EntityHandle entityId, glm::vec3 velocity);