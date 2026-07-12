#pragma once
#include <reactphysics3d/reactphysics3d.h>
#include "Platform.h"
#include "glm.hpp"

#define PHYSICS_TIMESTEP_SECONDS 1.0f/60.0f

typedef u32 RigidbodyType;
enum RigidbodyType_
{
	RigidbodyType_Static = rp3d::BodyType::STATIC,
	RigidbodyType_Kinematic = rp3d::BodyType::KINEMATIC,
	RigidbodyType_Dynamic = rp3d::BodyType::DYNAMIC,
};

typedef u32 ColliderType;
enum ColliderType_
{
	ColliderType_Invalid = 0,
	ColliderType_Box = 1,
	ColliderType_Sphere = 2,
};

struct Collider
{
	ColliderType Type;

	glm::vec3 Center;

	union
	{
		struct
		{
			glm::vec3 HalfSize;
		} Box;

		struct
		{
			f32 Radius;
		} Sphere;
	};
};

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

void Physics_ChangeRigidBodyType(void* rigidBodyPtr, RigidbodyType rigidBodyType);

void Physics_AddCollider(void* rigidBodyPtr, Collider* collider, glm::vec3 worldLossyScale);
void Physics_RemoveCollider(void* rigidBodyPtr);

void Physics_Pause(void* rigidbodyPtr);
void Physics_UnPause(void* rigidbodyPtr);

void Physics_Teleport(void* rigidbodyPtr, glm::vec3 worldPosition, glm::quat worldRotation);
void Physics_SetVelocity(void* rigidbodyPtr, glm::vec3 velocity);

u32 Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range, RaycastHit* buffer, u32 capacity, bool sorted);
RaycastHit Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range);
