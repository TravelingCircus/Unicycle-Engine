#include "Physics.h"

#include <reactphysics3d/reactphysics3d.h>
#include <gtx/matrix_decompose.hpp>

#include "Entity.h"
#include "Assets.h"

extern GameMemory g_GameMemory;

class PhysicsAllocator : public rp3d::MemoryAllocator
{
public:
	Page* PageAllocator = nullptr;

	void* allocate(size_t size) override;

	void release(void* pointer, size_t size) override;
};

class UnorderedRaycastCallback : public rp3d::RaycastCallback
{
public:
	RaycastHit* Buffer;
	u32 Capacity;
	u32 HitCount;

	virtual rp3d::decimal notifyRaycastHit(const rp3d::RaycastInfo& info);
};

struct Physics
{
	f32 AccumulatedTimesteps;

	PhysicsAllocator Allocator;
	rp3d::PhysicsCommon Common;
	rp3d::PhysicsWorld* World;
};

void Physics_Init(Page* pageAllocator)
{
	Physics* physics = ALLOC(g_GameMemory.PermanentArena, Physics, 1);
	g_GameMemory.Physics = physics;

	new (&physics->Allocator) PhysicsAllocator();//I fucking hate c++
	physics->Allocator.PageAllocator = pageAllocator;

	PhysicsAllocator* allocatorPtr = &physics->Allocator;
	new (&physics->Common) rp3d::PhysicsCommon(allocatorPtr);

	physics->World = physics->Common.createPhysicsWorld();

	//Floor Collider
	{
		// FIXME(yarik): Create floor collider from Floor object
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
	Physics* physics = (Physics*)g_GameMemory.Physics;

	physics->AccumulatedTimesteps += deltaTimeSeconds;
	while (physics->AccumulatedTimesteps > PHYSICS_TIMESTEP_SECONDS)
	{
		physics->World->update(PHYSICS_TIMESTEP_SECONDS);
		physics->AccumulatedTimesteps -= PHYSICS_TIMESTEP_SECONDS;
	}

	Assert(sizeof(rp3d::decimal) == 4);

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* entity = Entity_Get(iterator.Current);

		rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)entity->Rigidbody.Ptr;
		if (entity->Enabled && rigidbody != nullptr && !rigidbody->isSleeping() && rigidbody->isActive())
		{
			if (rigidbody->getType() == rp3d::BodyType::STATIC)
			{
				continue;
			}
			
			rp3d::Transform t = rigidbody->getTransform();
			rp3d::Vector3 p = t.getPosition();
			rp3d::Quaternion q = t.getOrientation();

			Transform worldPose{};
			worldPose.Position = glm::vec3(p.x, p.y, p.z);
			worldPose.Rotation = glm::quat(q.w, q.x, q.y, q.z);
			Entity_SetWorldPose(entity->Handle, worldPose);
		}
	}
}

void* Physics_AddRigidbody(EntityHandle entityId)
{
	Physics* physics = (Physics*)g_GameMemory.Physics;
	Entity* entity = Entity_Get(entityId);

	Transform worldPose = Entity_GetWorldPose(entityId);

	// Creating the Rigidbody
	rp3d::Transform worldTransform = rp3d::Transform();
	worldTransform.setPosition(rp3d::Vector3(worldPose.Position.x, worldPose.Position.y, worldPose.Position.z));
	worldTransform.setOrientation(rp3d::Quaternion(worldPose.Rotation.x, worldPose.Rotation.y, worldPose.Rotation.z, worldPose.Rotation.w));

	rp3d::RigidBody* rigidbody = physics->World->createRigidBody(worldTransform);
	rigidbody->setType((rp3d::BodyType)entity->Rigidbody.BodyType);
	rigidbody->setUserData((void*)entity->Handle);

	// Add Collider
	glm::vec3 worldLossyScale;
	{
		glm::quat localRotation = entity->Transform.Rotation;
		glm::mat3x3 localScaleMatrix = glm::mat3x3
		{
			entity->Transform.Scale.x, 0.0f, 0.0f,
			0.0f, entity->Transform.Scale.y, 0.0f,
			0.0f, 0.0f, entity->Transform.Scale.z
		};
		glm::mat3x3 localRS = glm::mat3_cast(localRotation) * localScaleMatrix;

		glm::quat worldRotation = localRotation;
		glm::mat3x3 worldRS = localRS;

		Entity* parent = Entity_Get(entity->Parent);
		while (parent->Handle != 0)
		{
			glm::quat parentRotation = parent->Transform.Rotation;
			glm::mat3x3 parentScaleMatrix = glm::mat3x3
			{
				parent->Transform.Scale.x, 0.0f, 0.0f,
				0.0f, parent->Transform.Scale.y, 0.0f,
				0.0f, 0.0f, parent->Transform.Scale.z
			};
			glm::mat3x3 parentRS = glm::mat3_cast(parentRotation) * parentScaleMatrix;

			worldRotation = parentRotation * worldRotation;
			worldRS = parentRS * worldRS;

			parent = Entity_Get(parent->Parent);
		}

		glm::mat3x3 worldRotationInverse = glm::mat3_cast(glm::inverse(worldRotation));
		glm::mat3x3 scaleAndSkew = worldRotationInverse * worldRS;
		worldLossyScale = glm::vec3(scaleAndSkew[0][0], scaleAndSkew[1][1], scaleAndSkew[2][2]);
	}

	Physics_AddCollider(rigidbody, &entity->Rigidbody.Collider, worldLossyScale);

	return rigidbody;
}

void Physics_RemoveRigidbody(void* rigidbodyPtr)
{
	if (rigidbodyPtr == nullptr)
	{
		return;
	}

	Physics* physics = (Physics*)g_GameMemory.Physics;

	rp3d::RigidBody* rigibody = (rp3d::RigidBody*)rigidbodyPtr;
	physics->World->destroyRigidBody(rigibody);
}

void Physics_ChangeRigidBodyType(void* rigidbodyPtr, RigidbodyType* entityRigidbodyType, RigidbodyType newRigidbodyType)
{
	if (rigidbodyPtr == nullptr)
	{
		return;
	}

	rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)rigidbodyPtr;

	rigidbody->setIsActive(false);

	// NOTE(yarik): It should be done somehow. Ideally NOT like this, but oh well, works for now
	if (entityRigidbodyType)
	{
		*entityRigidbodyType = newRigidbodyType;
	}

	rigidbody->setType((rp3d::BodyType)newRigidbodyType);

	rigidbody->setIsActive(true);
}

void Physics_AddCollider(void* rigidBodyPtr, Collider* collider, glm::vec3 worldLossyScale)
{
	if (rigidBodyPtr == nullptr)
	{
		return;
	}

	Physics* physics = (Physics*)g_GameMemory.Physics;

	// FIXME(yarik): Figure out how to allow negative scale.
	Assert(worldLossyScale.x > 0.0f && "Scale should have positive values!");
	Assert(worldLossyScale.y > 0.0f && "Scale should have positive values!");
	Assert(worldLossyScale.z > 0.0f && "Scale should have positive values!");

	// Setting up the collider
	rp3d::CollisionShape* shape = nullptr;
	rp3d::Transform colliderTransform = rp3d::Transform();
	switch (collider->Type)
	{
		case ColliderType_Box:
		{
			glm::vec3 halfExtent = collider->Box.HalfSize * worldLossyScale;
			shape = physics->Common.createBoxShape(rp3d::Vector3(halfExtent.x, halfExtent.y, halfExtent.z));

			glm::vec3 colliderCenterOffset = collider->Center * worldLossyScale;
			colliderTransform.setPosition(rp3d::Vector3(colliderCenterOffset.x, colliderCenterOffset.y, colliderCenterOffset.z));
		}
		break;

		case ColliderType_Sphere:
		{
			rp3d::decimal radius = collider->Sphere.Radius;
			shape = physics->Common.createSphereShape(radius);

			glm::vec3 colliderCenterOffset = collider->Center * worldLossyScale;
			colliderTransform.setPosition(rp3d::Vector3(colliderCenterOffset.x, colliderCenterOffset.y, colliderCenterOffset.z));
		}
		break;

		default:
		{
			Assert(false && "Unknown collider type");
			return;
		}
		break;
	}

	rp3d::RigidBody* rigidBody = (rp3d::RigidBody*)rigidBodyPtr;

	rigidBody->setIsActive(false);

	rigidBody->addCollider(shape, colliderTransform);
	rigidBody->updateMassPropertiesFromColliders();

	rigidBody->setIsActive(true);
	rigidBody->setIsSleeping(false);
}

void Physics_RemoveCollider(void* rigidBodyPtr)
{
	if (rigidBodyPtr == nullptr) return;

	rp3d::RigidBody* rigidBody = (rp3d::RigidBody*)rigidBodyPtr;

	rigidBody->setIsActive(false);

	rp3d::Collider* collider = rigidBody->getCollider(0);
	rigidBody->removeCollider(collider);

	rigidBody->setIsActive(true);
	rigidBody->setIsSleeping(false);
}

void Physics_Pause(void* rigidbodyPtr)
{
	if (rigidbodyPtr == nullptr) return;

	rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)rigidbodyPtr;
	
	u32 colliderCount = rigidbody->getNbColliders();
	for (u32 i = 0; i < colliderCount; i++)
	{
		rigidbody->getCollider(i)->setCollideWithMaskBits(0);
	}

	rigidbody->setIsActive(false);
}

void Physics_UnPause(void* rigidbodyPtr)
{
	if (rigidbodyPtr == nullptr) return;

	rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)rigidbodyPtr;

	u32 colliderCount = rigidbody->getNbColliders();
	for (u32 i = 0; i < colliderCount; i++)
	{
		rigidbody->getCollider(i)->setCollideWithMaskBits(0xFFFF);
	}

	rigidbody->setIsActive(true);
}

void Physics_Teleport(void* rigidbodyPtr, glm::vec3 worldPosition, glm::quat worldRotation)
{
	if (rigidbodyPtr == nullptr) return;

	rp3d::Transform transform = rp3d::Transform();
	transform.setPosition(rp3d::Vector3(worldPosition.x, worldPosition.y, worldPosition.z));
	transform.setOrientation(rp3d::Quaternion(worldRotation.x, worldRotation.y, worldRotation.z, worldRotation.w));

	rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)rigidbodyPtr;
	rigidbody->setTransform(transform);
}

void Physics_SetVelocity(void* rigidbodyPtr, glm::vec3 velocity)
{
	if (rigidbodyPtr == nullptr) return;

	rp3d::RigidBody* rigidbody = (rp3d::RigidBody*)rigidbodyPtr;
	rigidbody->setLinearVelocity(rp3d::Vector3(velocity.x, velocity.y, velocity.z));
}

#pragma region Raycasts
u32 Physics_Raycast(glm::vec3 start, glm::vec3 direction, f32 range, RaycastHit* buffer, u32 capacity, bool sorted)
{
	Physics* physics = (Physics*)g_GameMemory.Physics;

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

	return hitCount > 0
		? hits[0]
		: RaycastHit{};
}

rp3d::decimal UnorderedRaycastCallback::notifyRaycastHit(const rp3d::RaycastInfo& info)
{
	if (HitCount >= Capacity) return rp3d::decimal(0.0);

	Buffer[HitCount].RayFraction = info.hitFraction;
	Buffer[HitCount].Position = glm::vec3(info.worldPoint.x, info.worldPoint.y, info.worldPoint.z);
	Buffer[HitCount].Entity = (EntityHandle)info.body->getUserData();
	HitCount++;

	return rp3d::decimal(1.0);
}
#pragma endregion

#pragma region Allocator
void* PhysicsAllocator::allocate(size_t size)
{	// NOTE(nashik): These allocations MUST be 16 byte aligned
	return Page_Alloc(PageAllocator, size, 16);
}

void PhysicsAllocator::release(void* pointer, size_t size)
{
	Page_Free(PageAllocator, pointer);
}
#pragma endregion