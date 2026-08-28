#include "LLMPlanner.h"
#include "Entity.h"
#include "Physics.h"
#include "Rendering.h"
#include "Navigation.h"
#include "Serialization.h"

#include <SDL3/SDL.h>

extern GameMemory g_GameMemory;

void LLMPlanner_Init(GameMemory* gameMemory)
{
	LLMPlanner* planner = ALLOC(gameMemory->PermanentArena, LLMPlanner, 1);
	gameMemory->LLMPlanner = planner;
	*planner = LLMPlanner{};

	planner->PlanPool = Pool_InitAllocator(
		Wrap(AllocatorType::Arena, gameMemory->PermanentArena),
		sizeof(AIPlan), 32);

	planner->FactPool = Pool_InitAllocator(
		Wrap(AllocatorType::Arena, gameMemory->PermanentArena),
		sizeof(AIFact), 256);
}

static void LLMPlanner_UpdateObservations(EntityHandle agentHandle)
{
	Entity* agentEntity = Entity_Get(agentHandle);
}

AIAction* LLMPlanner_CollectAvailableActions(EntityHandle entityHandle, Arena* arena, u32* outActionCount)
{
	AIAction* actions = ALLOC(arena, AIAction, 128);

	Entity* entity = Entity_Get(entityHandle);

#define ADD_ACTION(action) actions[*outActionCount++] = action

	// Add Unique Actions
	{
		// Idle
		{
			AIAction idle = AIAction{};
			idle.Type = AIActionType_Idle;
			idle.Idle.Duration = 1.0f;
			ADD_ACTION(idle);
		}
	}

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* currentEntity = Entity_Get(iterator.Current);
		if (currentEntity->Handle == entity->Handle
			|| currentEntity->Type == EntityType_Nil
			|| currentEntity->Type == EntityType_Root
			|| currentEntity->Type == EntityType_Geometry)
		{
			continue;
		}

		AIAction move = AIAction{};
		move.Type = AIActionType_Move;
		move.Move.TargetPosition = currentEntity->WorldTRS[3];
		ADD_ACTION(move);

		switch (currentEntity->Type)
		{
		case EntityType_Interact:
		{
			switch (currentEntity->Data.Interact.Type)
			{
			case InteractType_Door:
			{
				Entity* door = Entity_Get(currentEntity->Data.Interact.ParamsStatic[0].Entity);

				AIFact precondition = AIFact{};
				precondition.Type = AIFactType_Entity_Position;
				precondition.Entity_Position.DistanceThreshold = 2.0f;
				precondition.Entity_Position.Position = currentEntity->WorldTRS[3];

				AIAction interact = AIAction{};
				interact.Type = AIActionType_Interact;
				interact.Interact.Target = currentEntity->Handle;
				interact.Interact.Params[0].Bool = !door->Data.Door.IsOpen;
				interact.Preconditions[interact.PreconditionCount++] = precondition;
				ADD_ACTION(interact);
			}
			break;
			}
		}
		break;

		case EntityType_Prop:
		{
			// Take Prop
			{
				AIFact precondition = AIFact{};
				precondition.Type = AIFactType_Entity_Position;
				precondition.Entity_Position.DistanceThreshold = 2.0f;
				precondition.Entity_Position.Position = currentEntity->WorldTRS[3];

				AIAction takeProp = AIAction{};
				takeProp.Type = AIActionType_TakeProp;
				takeProp.Preconditions[takeProp.PreconditionCount++] = precondition;
				takeProp.TakeProp.Prop = currentEntity->Handle;
				ADD_ACTION(takeProp);
			}
		}
		break;

		default:
			break;
		}
	}

	for (u32 i = 1; i < PropType_COUNT; i++)
	{
		PropType propType = (PropType)i;

		// Drop Prop
		{
			AIFact precondition = AIFact{};
			precondition.Type = AIFactType_Entity_HasProp;
			precondition.Entity_HasProp.PropType = propType;

			AIAction dropProp = AIAction{};
			dropProp.Type = AIActionType_DropProp;
			dropProp.Preconditions[dropProp.PreconditionCount++] = precondition;
			ADD_ACTION(dropProp);
		}
	}

#undef ADD_ACTION

	return actions;
}

bool LLMPlanner_DevisePlanFor(EntityHandle entityHandle)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;

	u32 availableActionCount = 0;
	AIAction* availableActions = LLMPlanner_CollectAvailableActions(entityHandle, g_GameMemory.FrameArena, &availableActionCount);
	
	Entity* box = Entity_Get(ENTITY_NIL_HANDLE);
	{
		EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
		while (Entity_IteratorNext(&iterator))
		{
			Entity* currentEntity = Entity_Get(iterator.Current);
			if (currentEntity->Type == EntityType_Prop
				&& currentEntity->Data.Prop.Type == PropType_CardboardBox)
			{
				box = currentEntity;
				break;
			}
		}
	}

	Entity* interact = Entity_Get(ENTITY_NIL_HANDLE);
	{
		EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
		while (Entity_IteratorNext(&iterator))
		{
			Entity* currentEntity = Entity_Get(iterator.Current);
			if (currentEntity->Type == EntityType_Interact)
			{
				interact = currentEntity;
				break;
			}
		}
	}

	AIAction action1 = AIAction{};
	{
		action1.Type = AIActionType_Move;
		//action1.Move.Speed = 2.5f;
		action1.Move.TargetPosition = box->WorldTRS[3];
	}

	AIAction action2 = AIAction{};
	{
		AIFact precondition = AIFact{};
		precondition.Type = AIFactType_Entity_Position;
		precondition.Entity_Position.DistanceThreshold = 2.0f;
		precondition.Entity_Position.Position = box->WorldTRS[3];

		action2.Type = AIActionType_TakeProp;
		action2.Preconditions[action2.PreconditionCount++] = precondition;
		action2.TakeProp.Prop = box->Handle;
	}

	AIAction action3 = AIAction{};
	{
		action3.Type = AIActionType_Move;
		//action3.Move.Speed = 1.5f;
		action3.Move.TargetPosition = glm::vec3(0.0f);
	}

	AIAction action4 = AIAction{};
	{
		AIFact precondition = AIFact{};
		precondition.Type = AIFactType_Entity_HasProp;
		precondition.Entity_HasProp.PropType = PropType_CardboardBox;

		action4.Type = AIActionType_DropProp;
		action4.Preconditions[action4.PreconditionCount++] = precondition;
	}

	AIAction action5 = AIAction{};
	{
		action5.Type = AIActionType_Idle;
		action5.Idle.Duration = 1.0f;
	}

	AIAction action6 = AIAction{};
	{
		action6.Type = AIActionType_Move;
		//action6.Move.Speed = 2.5f;
		action6.Move.TargetPosition = interact->WorldTRS[3];
	}

	AIAction action7 = AIAction{};
	{
		AIFact precondition = AIFact{};
		precondition.Type = AIFactType_Entity_Position;
		precondition.Entity_Position.DistanceThreshold = 2.0f;
		precondition.Entity_Position.Position = interact->WorldTRS[3];

		action7.Type = AIActionType_Interact;
		action7.Interact.Target = interact->Handle;
		action7.Interact.Params[0].Bool = !Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity)->Data.Door.IsOpen;
		action7.Preconditions[action7.PreconditionCount++] = precondition;
	}

	Entity* entity = Entity_Get(entityHandle);

	if (!entity->AI.Plan)
	{
		entity->AI.Plan = (AIPlan*)Pool_Alloc(planner->PlanPool, sizeof(AIPlan));
	}

	MemoryZero(entity->AI.Plan, sizeof(AIPlan));
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action1;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action2;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action3;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action4;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action5;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action6;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action7;

	return true;
}

static bool AI_CheckPrecondition(AIFact* precondition, Entity* entity)
{
	switch (precondition->Type)
	{
		case AIFactType_Entity_Position:
		{
			glm::vec3 targetPosition = precondition->Entity_Position.Position;
			glm::vec3 entityPosition = entity->WorldTRS[3];

			return glm::length(targetPosition - entityPosition) <= precondition->Entity_Position.DistanceThreshold;
		}
		break;

		case AIFactType_Entity_HasProp:
		{
			Entity* prop = Entity_Get(entity->HeldProp);
			
			return prop->Handle != ENTITY_NIL_HANDLE
				&& prop->Data.Prop.Type == precondition->Entity_HasProp.PropType;
		}
		break;
	}
}

enum AI_PlayActionResult
{
	AI_PlayActionResult_Success,
	AI_PlayActionResult_Failure,
	AI_PlayActionResult_Yield,
};

static AI_PlayActionResult AI_PlayAction(AIAction* action, AIPlan* plan, Entity* entity)
{
	World* world = (World*)g_GameMemory.World;

	AIActionTransientState* transientState = &plan->CurrentAction.Transient;

	switch (action->Type)
	{
		case AIActionType_Idle:
		{
			f32 seconds = SDL_GetTicks() / 1000.0f;

			if (transientState->Idle.EnterTime == 0.0f)
			{
				transientState->Idle.EnterTime = seconds;
				return AI_PlayActionResult_Yield;
			}
			else if (seconds - transientState->Idle.EnterTime >= action->Idle.Duration)
			{
				return AI_PlayActionResult_Success;
			}
			else
			{
				return AI_PlayActionResult_Yield;
			}
		}
		break;

		case AIActionType_Move:
		{
			glm::vec3 entityPosition = entity->WorldTRS[3];

			switch (plan->CurrentAction.State)
			{
				case 0: // Init
				{
					glm::vec3 targetPosition = action->Move.TargetPosition;

					Navigation_FreePath(&entity->AI.CurrentPath);
					entity->AI.CurrentPath = Navigation_FindPath(entityPosition, targetPosition);
					entity->AI.CurrentPathPoint = 1;

					plan->CurrentAction.State = 1;
					return AI_PlayActionResult_Yield;
				}
				break;

				case 1: // Loop
				{
					if (entity->AI.CurrentPathPoint == entity->AI.CurrentPath.Count)
					{
						// Finish Wandering
						Physics_SetVelocity(entity->Rigidbody.Ptr, glm::vec3(0.0f, 0.0f, 0.0f));
						
						return AI_PlayActionResult_Success;
					}
					else
					{
						glm::vec3 currentPathPoint = entity->AI.CurrentPath.Positions[entity->AI.CurrentPathPoint];
						glm::vec3 pathToPoint = currentPathPoint - entityPosition;
						f32 distanceToPoint = glm::length(pathToPoint);

						if (distanceToPoint <= AI_MOVE_DISTANCE_THRESHOLD)
						{
							// Next path point
							entity->AI.CurrentPathPoint++;
						}
						else
						{
							// Move towards current path point
							glm::vec3 direction = glm::normalize(pathToPoint);
							glm::vec3 velocity = direction * entity->MoveSpeed; // action->Move.Speed;
							Physics_SetVelocity(entity->Rigidbody.Ptr, velocity);
						}

						return AI_PlayActionResult_Yield;
					}
				}
				break;
			}
		}
		break;

		case AIActionType_Interact:
		{
			Entity* interact = Entity_Get(action->Interact.Target);
			if (interact->Handle == ENTITY_NIL_HANDLE)
			{
				return AI_PlayActionResult_Failure;
			}

			Assert(interact->Type == EntityType_Interact && "Sanity Check");
			
			switch (interact->Data.Interact.Type)
			{
				case InteractType_Door:
				{
					Entity* door = Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity);
					if (door->Handle == ENTITY_NIL_HANDLE)
					{
						return AI_PlayActionResult_Failure;
					}
					
					Assert(door->Type == EntityType_Door && "Sanity Check");

					bool shouldOpen = action->Interact.Params[0].Bool;

					while (door->Data.Door.IsOpen != shouldOpen)
					{
						door->Data.Door.ShouldChangeState = true;
						return AI_PlayActionResult_Yield;
					}

					return AI_PlayActionResult_Success;
				} break;

				default:
				{
					SDL_LogError(SDL_LOG_CATEGORY_ERROR, "AI_PlayAction(): Interact Type(%u) isn't implemented.", interact->Data.Interact.Type);
				}
				break;
			}
		}
		break;

		case AIActionType_TakeProp:
		{
			Entity* prop = Entity_Get(action->TakeProp.Prop);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				return AI_PlayActionResult_Failure;
			}

			Assert(prop->Type == EntityType_Prop && "Sanity Check");

			switch (plan->CurrentAction.State)
			{
				case 0: // Init
				{
					Transform pose = Entity_GetWorldPose(prop->Handle);

					Entity_Hierarchy_InsertAsLastChild(prop->Handle, entity->Handle);

					Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Kinematic);
					Physics_SetVelocity(prop->Rigidbody.Ptr, glm::vec3(0));

					f32 seconds = SDL_GetTicks() / 1000.0f;
					transientState->TakeProp.StartTime = seconds;
					transientState->TakeProp.StartPosition = pose.Position;
					transientState->TakeProp.StartRotation = pose.Rotation;
					plan->CurrentAction.State = 1;
					
					return AI_PlayActionResult_Yield;
				} break;

				case 1: // Animation Loop
				{
					f32 seconds = SDL_GetTicks() / 1000.0f;
					f32 t = (seconds - transientState->TakeProp.StartTime) / 2.0f;

					if (t < 1)
					{
						Physics_Teleport(prop->Rigidbody.Ptr,
							glm::mix(transientState->TakeProp.StartPosition, glm::vec3(entity->WorldTRS * glm::vec4(0, 1, -0.5f, 1)), t),
							glm::slerp(transientState->TakeProp.StartRotation, entity->Transform.Rotation, t)
						);

						return AI_PlayActionResult_Yield;
					}
					else
					{
						Physics_Teleport(prop->Rigidbody.Ptr,
							glm::vec3(entity->WorldTRS * glm::vec4(0, 1, -0.5f, 1)),
							entity->Transform.Rotation
						);
						
						Physics_Pause(prop->Rigidbody.Ptr);

						entity->HeldProp = prop->Handle;
						entity->MoveSpeed = ENTITY_MOVE_SPEED_SLOW;

						return AI_PlayActionResult_Success;
					}
				} break;

				default:
					return AI_PlayActionResult_Failure;
			}
		}
		break;

		case AIActionType_DropProp:
		{
			Entity* prop = Entity_Get(entity->HeldProp);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				Assert(false && "Sanity Check");
				return AI_PlayActionResult_Failure;
			}
			
			Assert(prop->Type == EntityType_Prop && "Sanity Check");

			Transform pose = Entity_GetWorldPose(prop->Handle);
			Entity_Hierarchy_InsertAsLastChild(prop->Handle, world->Root);

			Physics_Teleport(prop->Rigidbody.Ptr, pose.Position, pose.Rotation);
			Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Dynamic);
			Physics_UnPause(prop->Rigidbody.Ptr);

			entity->HeldProp = ENTITY_NIL_HANDLE;
			entity->MoveSpeed = ENTITY_MOVE_SPEED_NORMAL;

			return AI_PlayActionResult_Success;
		}
		break;

		default:
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "AI_PlayAction(): Action Type(%u) isn't implemented.", action->Type);
		}
		break;
	}

	return AI_PlayActionResult_Failure;
}

AI_TickPlanResult AI_TickPlan(EntityHandle entityHandle)
{
	Entity* entity = Entity_Get(entityHandle);

	AIPlan* plan = entity->AI.Plan;
	if (!plan)
	{
		return AI_TickPlanResult_NoPlan;
	}

	Assert(plan->ActionCount > 0 && "Sanity Check");

	AIAction* currentAction = &plan->Actions[plan->CurrentAction.Index];

	for (i32 i = 0; i < currentAction->PreconditionCount; i++)
	{
		AIFact* precondition = &currentAction->Preconditions[i];
		
		bool preconditionValid = AI_CheckPrecondition(precondition, entity);
		if (!preconditionValid)
		{
			return AI_TickPlanResult_FailedPrecondition;
		}
	}

	AI_PlayActionResult result = AI_PlayAction(currentAction, plan, entity);
	if (result == AI_PlayActionResult_Success)
	{
		u32 nextIndex = plan->CurrentAction.Index + 1;
		if (nextIndex < plan->ActionCount)
		{
			plan->CurrentAction = {};
			plan->CurrentAction.Index = nextIndex;
		}
		else
		{
			return AI_TickPlanResult_FinishedPlan; // Finished Plan
		}
	}
	
	return result == AI_PlayActionResult_Failure
		? AI_TickPlanResult_FailedAction
		: AI_TickPlanResult_Continue;
}