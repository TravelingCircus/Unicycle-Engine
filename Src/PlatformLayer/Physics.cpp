#include "Physics.h"

#include "Entity.h"

extern GameMemory _gameMemory;

struct Physics
{
	f32 AccumulatedTimesteps;

	PhysicsAllocator Allocator;
	rp3d::PhysicsCommon Common;
	rp3d::PhysicsWorld* World;
};

void Physics_Init(Memory::Page* pageAllocator)
{
	_gameMemory.Physics = Memory::Arena_Alloc(_gameMemory.PermanentArena, sizeof(Physics));
	Physics* physics = (Physics*)_gameMemory.Physics;

	new (&physics->Allocator) PhysicsAllocator();//I fucking hate c++
	physics->Allocator.PageAllocator = pageAllocator;

	PhysicsAllocator* allocatorPtr = &physics->Allocator;
	new (&physics->Common) rp3d::PhysicsCommon(allocatorPtr);

	physics->World = physics->Common.createPhysicsWorld();
}

void Physics_Update(f32 deltaTimeSeconds)
{
	Physics* physics = (Physics*)_gameMemory.Physics;

	physics->AccumulatedTimesteps += deltaTimeSeconds;
	while (physics->AccumulatedTimesteps > PHYSICS_TIMESTEP_SECONDS)
	{
		physics->World->update(PHYSICS_TIMESTEP_SECONDS);
		physics->AccumulatedTimesteps -= PHYSICS_TIMESTEP_SECONDS;
	}

	u32 index = 1;
	u32 updated = 0;
	while (updated < *_gameMemory.EntityCount)
	{
		Entity* entity = &((Entity*)_gameMemory.Entities)[index];
		if (_gameMemory.UsedEntities[index++]) updated++;
		else continue;
		
		rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)entity->Rigidbody;
		if (rigidbody != nullptr && rigidbody->isActive() && !rigidbody->isSleeping())
		{
			glm::mat4 worldTransform{};
			const rp3d::Transform& transform = rigidbody->getTransform();
			transform.getOpenGLMatrix((rp3d::decimal*)&worldTransform);
			Entity_SetGlobalTransform(entity->Id, &worldTransform);
		}
	}
}

#pragma region Allocator

void* PhysicsAllocator::allocate(size_t size)
{	//NOTE(nashik): These allocations MUST be 16 byte aligned
	return Memory::Page_Alloc(PageAllocator, size, 16);
}

void PhysicsAllocator::release(void* pointer, size_t size)
{
	Memory::Page_Free(PageAllocator, pointer);
}

#pragma endregion