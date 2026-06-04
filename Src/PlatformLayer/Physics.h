#pragma once
#include <reactphysics3d/reactphysics3d.h>
#include "Platform.h"
#include "Entity.h"
#include "glm.hpp"

#define PHYSICS_TIMESTEP_SECONDS 1.0f/60.0f

struct RaycastHit
{
    glm::vec3 Position;
    EntityHandle Entity;
    f32 RayFraction;
};

void Physics_Init(Page* pageAllocator);
void Physics_Update(f32 deltaTimeSeconds);

void* Physics_AddRigidbody(EntityHandle entityHandle);
void Physics_RemoveRigidbody(void* rigidbody);

void Physics_Teleport(void* rigidbodyPtr, glm::mat4x4* newTRS);
void Physics_SetVelocity(void* rigidbodyPtr, glm::vec3 velocity);

u32 Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range, RaycastHit* buffer, u32 capacity, bool sorted);
RaycastHit Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range);
