#include "Physics.h"

#include "Entity.h"
#include "Assets.h"
#include "ImGui.h"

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

	//Creating The Floor Collider
	{
		//Creating the Rigidbody
		rp3d::Transform worldTransform = rp3d::Transform();
		rp3d::RigidBody* rigidbody = physics->World->createRigidBody(worldTransform);
		rigidbody->setType(rp3d::BodyType::STATIC);

		//Creating a Box Collider
		rp3d::BoxShape* shape = physics->Common.createBoxShape(rp3d::Vector3(200, 0.1f, 200));
		rp3d::Transform colliderTransform = rp3d::Transform();
		rigidbody->addCollider(shape, colliderTransform);
	}
}

void Physics_Update(f32 deltaTimeSeconds)
{
	Physics* physics = (Physics*)_gameMemory.Physics;
	Entities* entities = (Entities*)_gameMemory.Entities;

	physics->AccumulatedTimesteps += deltaTimeSeconds;
	while (physics->AccumulatedTimesteps > PHYSICS_TIMESTEP_SECONDS)
	{
		physics->World->update(PHYSICS_TIMESTEP_SECONDS);
		physics->AccumulatedTimesteps -= PHYSICS_TIMESTEP_SECONDS;
	}

	u32 index = 1;
	u32 updated = 0;
	while (updated < entities->EntitiesCount)
	{
		Entity* entity = Entity_Get(index);
		if (entities->UsedEntities[index++]) updated++;
		else continue;
		
		rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)entity->Rigidbody;
		if (rigidbody != nullptr && rigidbody->isActive() && !rigidbody->isSleeping())
		{
			glm::mat4 worldTransform{};
			const rp3d::Transform& transform = rigidbody->getTransform();
			transform.getOpenGLMatrix((rp3d::decimal*)&worldTransform);
			Entity_SetWorldlTransform(entity->Id, &worldTransform);
		}
	}
}

void Physics_AddRigidbody(EntityId entityId)
{
	Physics* physics = (Physics*)_gameMemory.Physics;
	Entity* entity = Entity_Get(entityId);

	//Creating the Rigidbody
	rp3d::Transform worldTransform = rp3d::Transform();
	glm::mat4x4 worldMatrix = Entity_GetWorldTransform(entityId);
	worldTransform.setFromOpenGL((rp3d::decimal*)&worldMatrix);
	
	rp3d::RigidBody* rigidbody = physics->World->createRigidBody(worldTransform);
	rigidbody->setType(rp3d::BodyType::DYNAMIC);

	entity->Rigidbody = rigidbody;

	//Creating a Box Collider
	Asset* model = Assets_Get(entity->ModelId, AssetType_Model);

	glm::vec3 halfExtent = (model->Model.bbMax - model->Model.bbMin)/2.0f;
	rp3d::BoxShape* shape = physics->Common.createBoxShape(rp3d::Vector3(halfExtent.x, halfExtent.y, halfExtent.z));

	rp3d::Transform colliderTransform = rp3d::Transform();
	glm::vec3 colliderOffset = model->Model.bbMin + halfExtent;
	colliderTransform.setPosition(rp3d::Vector3(colliderOffset.x, colliderOffset.y, colliderOffset.z));
	rigidbody->addCollider(shape, colliderTransform);

	rigidbody->updateMassPropertiesFromColliders();
}

void Physics_Teleport(EntityId entityId, glm::mat4x4* newTRS)
{
	Entity* entity = Entity_Get(entityId);
	Assert(entity->Rigidbody != nullptr);

	rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)entity->Rigidbody;
	rp3d::Transform transform = rp3d::Transform();
	transform.setFromOpenGL((rp3d::decimal*)newTRS);
	rigidbody->setTransform(transform);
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