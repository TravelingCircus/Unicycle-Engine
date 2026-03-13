#include "Physics.h"

#include <gtx/matrix_decompose.hpp>

#include "Entity.h"
#include "Assets.h"
#include "ImGui.h"
#include "Rendering.h"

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

	//Floor Collider
	{
		rp3d::Transform worldTransform = rp3d::Transform();
		rp3d::RigidBody* rigidbody = physics->World->createRigidBody(worldTransform);
		rigidbody->setType(rp3d::BodyType::STATIC);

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

	glm::vec3 color = green;

	u32 index = 1;
	u32 updated = 0;
	while (updated < entities->EntitiesCount)
	{
		Entity* entity = Entity_Get(index);
		if (entities->UsedEntities[index++]) updated++;
		else continue;
		Assert(sizeof(rp3d::decimal) == 4);
		rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)entity->Rigidbody;
		if (entity->Enabled && rigidbody != nullptr && rigidbody->isActive())// && !rigidbody->isSleeping())
		{
			//if (rigidbody->getType() == rp3d::BodyType::STATIC) continue;

			rp3d::Transform t = rigidbody->getTransform();
			rp3d::Vector3 p = t.getPosition();
			rp3d::Quaternion q = t.getOrientation();

			Transform worldPose{};
			worldPose.Position = glm::vec3(p.x, p.y, p.z);
			worldPose.Rotation = glm::quat(q.w, q.x, q.y, q.z);
			Entity_SetWorldPose(entity->Id, worldPose);

			rp3d::Collider* collider = rigidbody->getCollider(0);
			rp3d::AABB aabb = collider->getWorldAABB();
			rp3d::Vector3 min = aabb.getMin();
			rp3d::Vector3 max = aabb.getMax();

			color.x += 0.025f;
			color.z += 0.05f;

			Debug_Line(glm::vec3(min.x, min.y, min.z), glm::vec3(max.x, max.y, max.z), color);

			Debug_Line(glm::vec3(min.x, min.y, min.z), glm::vec3(min.x, max.y, min.z), color);
			Debug_Line(glm::vec3(min.x, min.y, max.z), glm::vec3(min.x, max.y, max.z), color);
			Debug_Line(glm::vec3(max.x, min.y, min.z), glm::vec3(max.x, max.y, min.z), color);
			Debug_Line(glm::vec3(max.x, min.y, max.z), glm::vec3(max.x, max.y, max.z), color);

			Debug_Line(glm::vec3(min.x, max.y, max.z), glm::vec3(max.x, max.y, max.z), color);
			Debug_Line(glm::vec3(max.x, max.y, min.z), glm::vec3(max.x, max.y, max.z), color);
			Debug_Line(glm::vec3(min.x, max.y, min.z), glm::vec3(max.x, max.y, min.z), color);
			Debug_Line(glm::vec3(min.x, max.y, min.z), glm::vec3(min.x, max.y, max.z), color);

			Debug_Line(glm::vec3(min.x, min.y, max.z), glm::vec3(max.x, min.y, max.z), color);
			Debug_Line(glm::vec3(max.x, min.y, min.z), glm::vec3(max.x, min.y, max.z), color);
			Debug_Line(glm::vec3(min.x, min.y, min.z), glm::vec3(max.x, min.y, min.z), color);
			Debug_Line(glm::vec3(min.x, min.y, min.z), glm::vec3(min.x, min.y, max.z), color);
		}
	}
}

void Physics_AddRigidbody(EntityId entityId, rp3d::BodyType type)
{
	Physics* physics = (Physics*)_gameMemory.Physics;
	Entity* entity = Entity_Get(entityId);

	Transform worldPose = Entity_GetWorldPose(entityId);

	glm::vec3 scale = entity->Transform.Scale;
	Entity* parent = Entity_Get(entity->Parent);
	while (parent->Id != 0)
	{
		scale *= parent->Transform.Scale;
		parent = Entity_Get(parent->Parent);
	}

	//Creating the Rigidbody
	rp3d::Transform worldTransform = rp3d::Transform();
	worldTransform.setPosition(rp3d::Vector3(worldPose.Position.x, worldPose.Position.y, worldPose.Position.z));
	worldTransform.setOrientation(rp3d::Quaternion(worldPose.Rotation.x, worldPose.Rotation.y, worldPose.Rotation.z, worldPose.Rotation.w));

	rp3d::RigidBody* rigidbody = physics->World->createRigidBody(worldTransform);
	rigidbody->setType(type);
	entity->Rigidbody = rigidbody;
	rigidbody->setUserData((void*)entity->Id);

	//Creating a Box Collider
	Asset* model = Assets_Get(entity->ModelId, AssetType_Model);

	glm::vec3 halfExtent = ((model->Model.bbMax - model->Model.bbMin) / 2.0f) * scale;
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
	if (rigidbody->getType() == rp3d::BodyType::STATIC) return;

	rp3d::Transform transform = rp3d::Transform();
	transform.setFromOpenGL((rp3d::decimal*)newTRS);
	rigidbody->setTransform(transform);
}

void Physics_SetVelocity(EntityId entityId, glm::vec3 velocity)
{
	Physics* physics = (Physics*)_gameMemory.Physics;
	Entity* entity = Entity_Get(entityId);
	Assert(entity->Rigidbody != nullptr);

	rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)entity->Rigidbody;
	rigidbody->setLinearVelocity(rp3d::Vector3(velocity.x, velocity.y, velocity.z));
}

#pragma region Raycasts
u32 Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range, RaycastHit* buffer, u32 capacity, bool sorted)
{
	Physics* physics = (Physics*)_gameMemory.Physics;

	glm::vec3 target = start + glm::normalize(direction) * range;

	rp3d::Ray ray(
		rp3d::Vector3(start.x, start.y, start.z),
		rp3d::Vector3(target.x, target.y, target.z));

	UnorderedRaycastCallback callback;
	callback.Buffer = buffer;
	callback.Capacity = capacity;
	callback.HitCount = 0;

	physics->World->raycast(ray, &callback);

	if (sorted)
	{
		u32 i = 1;
		while (i < callback.HitCount)
		{
			if (buffer[i].RayFraction < buffer[i - 1].RayFraction)
			{
				RaycastHit temp = buffer[i];
				buffer[i] = buffer[i - 1];
				buffer[i - 1] = temp;
			}
		}
	}

	return callback.HitCount;
}

RaycastHit Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range)
{
	RaycastHit hits[10];
	u32 hitCount = Physics_Raycast(
		start, direction, range, 
		hits, sizeof(hits) / sizeof(RaycastHit), 
		true);

	if (hitCount == 0) return RaycastHit{};
	return hits[0];
}

rp3d::decimal UnorderedRaycastCallback::notifyRaycastHit(const rp3d::RaycastInfo& info)
{
	if (HitCount >= Capacity) return rp3d::decimal(0.0);

	Buffer[HitCount].RayFraction = info.hitFraction;
	Buffer[HitCount].Position = glm::vec3(info.worldPoint.x, info.worldPoint.y, info.worldPoint.z);
	Buffer[HitCount].Entity = (EntityId)info.body->getUserData();
	HitCount++;

	return rp3d::decimal(1.0);
}
#pragma endregion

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