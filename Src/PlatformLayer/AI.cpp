#include "AI.h"
#include "LLMPlanner.h"
#include "DecisionModel.h"
#include "Game.h"
#include "Entity.h"
#include "Physics.h"
#include "Rendering.h"
#include "Navigation.h"
#include <SDL3/SDL_Log.h>

extern GameMemory g_GameMemory;
extern String g_FormalizationPrompt;

void AI_Init(GameMemory* gameMemory)
{
	AI* ai = ALLOC(gameMemory->PermanentArena, AI, 1);
	gameMemory->AI = ai;
	*ai = AI{};

	ai->PlanPool = Pool_InitAllocator(
		Wrap(AllocatorType_Arena, gameMemory->PermanentArena),
		sizeof(AIPlan), 16);

	ai->ModelNodePool = Pool_InitAllocator(
		Wrap(AllocatorType_Arena, gameMemory->PermanentArena),
		sizeof(ModelNode), 256);
}

static void WorldModel_ModelEntity(EntityHandle entityHandle, EntityModelData* outData)
{
	Entity* entity = Entity_Get(entityHandle);

	outData->Position = glm::vec3(entity->WorldTRS[3]);

	switch (entity->Type)
	{
	case EntityType_Scientist:
	{
		outData->Scientist.IsAlive = entity->Alive;
	}
	break;

	case EntityType_Prop:
	{

	}
	break;

	case EntityType_Interact:
	{

	}
	break;

	default:
		Assert(false && "This entity type should not be modelled!");
	}
}

void WorldModel_UpdateObservations(EntityHandle agentHandle)
{
	Entity* agent = Entity_Get(agentHandle);
	if (agent->Handle == ENTITY_NIL_HANDLE)
	{
		return;
	}

	AI* ai = (AI*)g_GameMemory.AI;
	WorldModel* worldModel = &agent->AI.WorldModel;

	f32 timestampSeconds = SDL_GetTicks() / 1000.0f;

	// Check if the agent has moved to another room
	Entity* foundRoom = Entity_Get(Entity_FindRoom(agentHandle));
	bool roomChanged =
		(worldModel->CurrentRoom != nullptr && foundRoom->Handle != ENTITY_NIL_HANDLE && worldModel->CurrentRoom->Room.Handle != foundRoom->Handle)
		|| (worldModel->CurrentRoom == nullptr && foundRoom->Handle != ENTITY_NIL_HANDLE);
	if (roomChanged)
	{
		// Process all door connections to adjacent rooms
		for (i32 i = 0; i < foundRoom->Data.Room.DoorsCount; i++)
		{
			Entity* door = Entity_Get(foundRoom->Data.Room.Doors[i]);

			Assert((foundRoom->Handle == door->Data.Door.RoomA || foundRoom->Handle == door->Data.Door.RoomB) && "Sanity Check");
			Entity* oppositeRoom = Entity_Get(foundRoom->Handle == door->Data.Door.RoomA ? door->Data.Door.RoomB : door->Data.Door.RoomA);

			// Try to find opposite room in the list of known rooms
			ModelNode* roomNode = worldModel->RoomList;
			while (roomNode != nullptr && roomNode->Room.Handle != oppositeRoom->Handle)
			{
				roomNode = roomNode->Room.Next;
			}

			// If not found, add a new room to the list
			if (roomNode == nullptr)
			{
				roomNode = (ModelNode*)Pool_Alloc(ai->ModelNodePool, sizeof(ModelNode));
				*roomNode = ModelNode{};
				roomNode->Room.Handle = oppositeRoom->Handle;
				roomNode->Room.Visited = false;

				SLLStackPush_N(worldModel->RoomList, roomNode, Room.Next);
			}
		}

		// Process current room itself
		{
			// Try to find entered room in the list of known rooms
			ModelNode* roomNode = worldModel->RoomList;
			while (roomNode != nullptr && roomNode->Room.Handle != foundRoom->Handle)
			{
				roomNode = roomNode->Room.Next;
			}

			// If not found, add a new room to the list
			if (roomNode == nullptr)
			{
				roomNode = (ModelNode*)Pool_Alloc(ai->ModelNodePool, sizeof(ModelNode));
				*roomNode = ModelNode{};
				roomNode->Room.Handle = foundRoom->Handle;

				roomNode->Room.Next = worldModel->RoomList;
				worldModel->RoomList = roomNode;
			}

			roomNode->Room.Visited = true;
			worldModel->CurrentRoom = roomNode;
		}
	}

	if (worldModel->CurrentRoom != nullptr)
	{
		Marker tempMarker = Arena_Marker(g_GameMemory.FrameArena);

		worldModel->CurrentRoom->Timestamp = timestampSeconds;

		// WISDOM(nashik): 
		//	Here we try to observe the entities within the current room. It goes smth like this:
		// 1. Make a DLL of all (real) entities in the room (this step could be removed later by introducing a separate data structure).			   
		// 2. Go through known entities and check for inconsistensies, each time removing the entity from the list of real entities.				
		//   2.1. If model entity isn't present in the "real" list, it was removed
		//   2.2. If there is an inconsistency, the old state of the model entity is copied and preserved to be deleted after the next replanning.			     
		// 3. All the entities still left in the "real" list are new.
		// 4. Remove Current Room's new entities from other rooms.

		struct EntityNode
		{
			EntityHandle Handle;
			EntityNode* Next;
			EntityNode* Prev;
		};

		struct
		{
			EntityNode* First;
			EntityNode* Last;
			u32 Count;
		} realList = {};

		// Step 1
		{
			EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
			while (Entity_IteratorNext(&iterator))
			{
				Entity* entity = Entity_Get(iterator.Current);

				// NOTE(yarik): Do not add Doors to realList.
				if ((entity->Type == EntityType_Prop
					|| (entity->Type == EntityType_Interact && entity->Data.Interact.Type != InteractType_Door)
					|| entity->Type == EntityType_Scientist)
					&& entity->Handle != agent->Handle)
				{
					bool isInCurrentRoom = Entity_RoomContains(worldModel->CurrentRoom->Room.Handle, glm::vec2(entity->WorldTRS[3].x, entity->WorldTRS[3].z));
					if (!isInCurrentRoom)
					{
						continue;
					}

					EntityNode* node = ALLOC(g_GameMemory.FrameArena, EntityNode, 1);
					node->Handle = entity->Handle;

					realList.Count++;
					DLLPushBack(realList.First, realList.Last, node);
				}
			}
		}

		// Step 2
		{
			ModelNode* modelEntity = worldModel->CurrentRoom->Room.Entities.First;
			while (modelEntity != nullptr)
			{
				// capture these before the removal branch (below) potentially
				// rewrites modelEntity->Entity.Next to link into RemovedEntities.
				ModelNode* nextModelEntity = modelEntity->Entity.Next;

				modelEntity->Timestamp = timestampSeconds;

				// Step 2.1
				Entity* realEntity = Entity_Get(ENTITY_NIL_HANDLE);
				EntityNode* realEntityNode = realList.First;
				{
					while (realEntityNode != nullptr)
					{
						if (realEntityNode->Handle == modelEntity->Entity.Handle)
						{
							realEntity = Entity_Get(modelEntity->Entity.Handle);
							break;
						}

						realEntityNode = realEntityNode->Next;
					}
				}

				// model entity no longer exists in this room
				if (realEntity->Handle == ENTITY_NIL_HANDLE)
				{
					modelEntity->Entity.Changed = true;

					worldModel->CurrentRoom->Room.Entities.Count--;
					DLLRemove_NP(
						worldModel->CurrentRoom->Room.Entities.First,
						worldModel->CurrentRoom->Room.Entities.Last,
						modelEntity,
						Entity.Next, Entity.Prev
					);

					Pool_Free(ai->ModelNodePool, modelEntity);
				}
				else
				{
					// Step 2.2
					// collect the current state of the real entity
					EntityModelData newModelEntityData{};
					WorldModel_ModelEntity(realEntity->Handle, &newModelEntityData);

					// if current state differs from model, save current model as old
					bool equal = !MemoryCompare(&newModelEntityData, &modelEntity->Entity.Data, sizeof(EntityModelData));
					if (!equal && modelEntity->Entity.Old == nullptr)
					{
						ModelNode* old = (ModelNode*)Pool_Alloc(ai->ModelNodePool, sizeof(ModelNode));
						*old = *modelEntity;
						modelEntity->Entity.Old = old;
						modelEntity->Entity.Changed = true;
						modelEntity->Entity.Data = newModelEntityData;
					}

					realList.Count--;
					DLLRemove(realList.First, realList.Last, realEntityNode);
				}

				modelEntity = nextModelEntity;
			}
		}

		// If there are any entities left
		if (realList.Count > 0)
		{
			// NOTE(yarik): At this point, realList only contains entities that are new for the current room.

			// Step 3
			{
				EntityNode* node = realList.First;
				while (node != nullptr)
				{
					ModelNode* newEntityModel = (ModelNode*)Pool_Alloc(ai->ModelNodePool, sizeof(ModelNode));
					MemoryZero(newEntityModel, sizeof(ModelNode));

					newEntityModel->Timestamp = timestampSeconds;
					newEntityModel->Entity.Changed = true;
					newEntityModel->Entity.Handle = node->Handle;
					WorldModel_ModelEntity(node->Handle, &newEntityModel->Entity.Data);

					worldModel->CurrentRoom->Room.Entities.Count++;
					DLLPushBack_NP(
						worldModel->CurrentRoom->Room.Entities.First,
						worldModel->CurrentRoom->Room.Entities.Last,
						newEntityModel,
						Entity.Next, Entity.Prev
					);

					node = node->Next;
				}
			}

			// Step 4 - Remove Current Room's new entities from other rooms
			{
				ModelNode* roomNode = worldModel->RoomList;
				while (roomNode != nullptr)
				{
					// Skip current Room
					if (roomNode == worldModel->CurrentRoom)
					{
						roomNode = roomNode->Room.Next;
						continue;
					}

					ModelNode* entityNode = roomNode->Room.Entities.First;
					while (entityNode != nullptr)
					{
						// capture these before the removal branch (below) potentially
						// rewrites modelEntity->Entity.Next to link into RemovedEntities.
						ModelNode* nextEntityNode = entityNode->Entity.Next;

						EntityNode* entityToRemoveNode = realList.First;
						while (entityToRemoveNode != nullptr)
						{
							if (entityToRemoveNode->Handle == entityNode->Entity.Handle)
							{
								Entity* entity = Entity_Get(entityToRemoveNode->Handle);
								if (!(entity->Type == EntityType_Interact && entity->Data.Interact.Type == InteractType_Door))
								{
									entityNode->Entity.Changed = true;

									roomNode->Room.Entities.Count--;
									DLLRemove_NP(
										roomNode->Room.Entities.First,
										roomNode->Room.Entities.Last,
										entityNode,
										Entity.Next, Entity.Prev
									);

									Pool_Free(ai->ModelNodePool, entityNode);
									break;
								}
							}

							entityToRemoveNode = entityToRemoveNode->Next;
						}

						entityNode = nextEntityNode;
					}

					roomNode = roomNode->Room.Next;
				}
			}
		}

		Arena_Free(g_GameMemory.FrameArena, tempMarker);
	}
}

enum AI_PlayActionResult
{
	AI_PlayActionResult_Success,
	AI_PlayActionResult_Failure,
	AI_PlayActionResult_Yield,
};

static AI_PlayActionResult AI_PlayAction(AIAction* action, AIPlan* plan, Entity* entity, String* outFailureReason)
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
				Entity* targetEntity = Entity_Get(action->Target);

				glm::vec3 targetPosition = glm::vec3(targetEntity->WorldTRS[3].x, 0, targetEntity->WorldTRS[3].z);

				if (targetEntity->Type == EntityType_Room)
				{
	#if 1
					EntityHandle entityRoom = Entity_FindRoom(glm::vec2(entity->WorldTRS[3].x, entity->WorldTRS[3].z));

					bool canMove = false;
					if (targetEntity->Handle != entityRoom)
					{
						for (i32 i = 0; i < targetEntity->Data.Room.DoorsCount; i++)
						{
							Entity* door = Entity_Get(targetEntity->Data.Room.Doors[i]);
							Entity* doorParent = Entity_Get(door->Parent);

							if (door->Data.Door.IsOpen)
							{
								canMove = true;
							}

							if (entityRoom == door->Data.Door.RoomA)
							{
								targetPosition = doorParent->WorldTRS * glm::vec4(door->Data.Door.OffMeshLinkB, 1);
								break;
							}
							else if (entityRoom == door->Data.Door.RoomB)
							{
								targetPosition = doorParent->WorldTRS * glm::vec4(door->Data.Door.OffMeshLinkA, 1);
								break;
							}
						}
					}

					if (!canMove)
					{
						*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Can't go to the %S room. Doors are closed!", targetEntity->Name);
						return AI_PlayActionResult_Failure;
					}
	#endif
				}
				else if (targetEntity->Type == EntityType_Interact)
				{
					Entity* interact = targetEntity;
					if (interact->Data.Interact.Type == InteractType_Door)
					{
						EntityHandle entityRoom = Entity_FindRoom(glm::vec2(entity->WorldTRS[3].x, entity->WorldTRS[3].z));

						Entity* door = Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity);

						if (entityRoom == door->Data.Door.RoomA)
						{
							targetPosition = interact->WorldTRS * glm::vec4(door->Data.Door.OffMeshLinkA, 1);
						}
						else if (entityRoom == door->Data.Door.RoomB)
						{
							targetPosition = interact->WorldTRS * glm::vec4(door->Data.Door.OffMeshLinkB, 1);
						}
					}
				}
				else if (targetEntity->Type == EntityType_Prop)
				{
					Entity* prop = targetEntity;
					EntityHandle propRoomHandle = Entity_FindRoom(glm::vec2(prop->WorldTRS[3].x, prop->WorldTRS[3].z));
					EntityHandle entityRoomHandle = Entity_FindRoom(glm::vec2(entity->WorldTRS[3].x, entity->WorldTRS[3].z));

					glm::vec3 directionFromProp = glm::vec3(0);
					if (propRoomHandle == entityRoomHandle)
					{
						directionFromProp = entity->WorldTRS[3] - prop->WorldTRS[3];
					}
					else
					{
						Entity* propRoom = Entity_Get(propRoomHandle);

						Entity* doorBetweenRooms = nullptr;
						bool propRoomConnectedToEntityRoom = false;
						for (i32 i = 0; i < propRoom->Data.Room.DoorsCount; i++)
						{
							Entity* door = Entity_Get(propRoom->Data.Room.Doors[i]);

							if (door->Data.Door.RoomA == entityRoomHandle
								|| door->Data.Door.RoomB == entityRoomHandle)
							{
								doorBetweenRooms = door;
								propRoomConnectedToEntityRoom = true;
								break;
							}
						}

						if (propRoomConnectedToEntityRoom)
						{
							Entity* doorParent = Entity_Get(doorBetweenRooms->Parent);

							glm::vec4 doorExit = propRoom->Handle == doorBetweenRooms->Data.Door.RoomA
								? doorParent->WorldTRS * glm::vec4(doorBetweenRooms->Data.Door.OffMeshLinkA, 1)
								: doorParent->WorldTRS * glm::vec4(doorBetweenRooms->Data.Door.OffMeshLinkB, 1);
							directionFromProp = doorExit - prop->WorldTRS[3];
						}
						else
						{
							directionFromProp = (prop->WorldTRS * glm::vec4(0, 0, 1, 1)) - prop->WorldTRS[3];
						}
					}

					directionFromProp = glm::normalize(directionFromProp);
					targetPosition += directionFromProp;
				}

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
						glm::vec3 velocity = direction * entity->MoveSpeed;
						Physics_SetVelocity(entity->Rigidbody.Ptr, velocity);
					}

					glm::vec3 finalPathPoint = entity->AI.CurrentPath.Positions[entity->AI.CurrentPath.Count - 1];
					Debug_Arrow(finalPathPoint, finalPathPoint + glm::vec3(0.0f, 2.0f, 0.0f), blue, 0.175f, 0.0f);

					return AI_PlayActionResult_Yield;
				}
			}
			break;
			}
		}
		break;

		case AIActionType_TakeProp:
		{
			Entity* prop = Entity_Get(action->Target);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to take NIL prop", STR_ARG(entity->Name), entity->Handle);

				*outFailureReason = STR("Invalid prop handle.");
				return AI_PlayActionResult_Failure;
			}

			if (entity->HeldProp == prop->Handle)
			{
				// Already holding that prop OR completed picking it up
				return AI_PlayActionResult_Success;
			}
			else if (entity->HeldProp != ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to take " STR_FMT " [%u] prop while already holding the prop " STR_FMT " [%u]",
					STR_ARG(entity->Name), entity->Handle, STR_ARG(Entity_Get(entity->HeldProp)->Name), entity->HeldProp, STR_ARG(prop->Name), prop->Handle);

				Entity* heldProp = Entity_Get(entity->HeldProp);
				*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Already holding a prop %S [%u].", heldProp->Name, heldProp->Handle);
				return AI_PlayActionResult_Failure;
			}

			if (prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to take entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(entity->Name), entity->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(prop->Type)));

				*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Can't take entity of type %S! Only entities of Prop type are allowed to be picked up!", EntityType_ToString(prop->Type));
				return AI_PlayActionResult_Failure;
			}

			// NOTE(yarik): At this point, we just have started or are picking up a prop

			// Start Animation
			if (!prop->Data.Prop.IsAnimating)
			{
				Game_TakeProp(entity->Handle, prop->Handle);
			}

			return AI_PlayActionResult_Yield;
		}
		break;

		case AIActionType_DropProp:
		{
			Entity* prop = Entity_Get(entity->HeldProp);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to drop prop while holding nothing.",
					STR_ARG(entity->Name), entity->Handle);

				return AI_PlayActionResult_Success;
			}

			if (prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] dropped entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(entity->Name), entity->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(entity->Type)));
			}

			Game_DropProp(entity->Handle);
			return AI_PlayActionResult_Success;
		}
		break;

		case AIActionType_LockDoor:
		case AIActionType_UnlockDoor:
		{
			Entity* interact = Entity_Get(action->Target);
			if (interact->Handle == ENTITY_NIL_HANDLE)
			{
				*outFailureReason = STR("Invalid interact target handle.");
				return AI_PlayActionResult_Failure;
			}

			Assert(interact->Type == EntityType_Interact && "Sanity Check");
			Assert(interact->Data.Interact.Type == InteractType_Door && "Sanity Check");

			Entity* door = Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity);
			if (door->Handle == ENTITY_NIL_HANDLE)
			{
				*outFailureReason = STR("Invalid interact door handle.");
				return AI_PlayActionResult_Failure;
			}
			Assert(door->Type == EntityType_Door && "Sanity Check");

			// Check whether key is present and suitable
			{
				if (entity->HeldProp == ENTITY_NIL_HANDLE)
				{
					*outFailureReason = STR("Agent doesn't hold any key.");
					return AI_PlayActionResult_Failure;
				}
			
				Entity* key = Entity_Get(entity->HeldProp);
				if (key->Type != EntityType_Prop
					|| key->Data.Prop.Type != PropType_Key)
				{
					*outFailureReason = STR("Agent doesn't hold any key.");
					return AI_PlayActionResult_Failure;
				}

				if (key->Data.Prop.Key.TargetDoor != ENTITY_NIL_HANDLE
					&& key->Data.Prop.Key.TargetDoor != door->Handle)
				{
					*outFailureReason = STR("Key doesn't match target door.");
					return AI_PlayActionResult_Failure;
				}
			}

			bool lockDoor = action->Type == AIActionType_LockDoor;
			if (door->Data.Door.IsLocked != lockDoor)
			{
				// Start Animation
				if (!door->Data.Door.IsChangingState)
				{
					if (action->Type == AIActionType_LockDoor)
					{
						Game_LockDoor(door->Handle);
					}
					else
					{
						Game_UnlockDoor(door->Handle);
					}
				}

				return AI_PlayActionResult_Yield;
			}

			return AI_PlayActionResult_Success;
		}
		break;

		case AIActionType_OpenDoor:
		case AIActionType_CloseDoor:
		{
			Entity* interact = Entity_Get(action->Target);
			if (interact->Handle == ENTITY_NIL_HANDLE)
			{
				*outFailureReason = STR("Invalid interact target handle.");
				return AI_PlayActionResult_Failure;
			}

			Assert(interact->Type == EntityType_Interact && "Sanity Check");
			Assert(interact->Data.Interact.Type == InteractType_Door && "Sanity Check");

			Entity* door = Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity);
			if (door->Handle == ENTITY_NIL_HANDLE)
			{
				*outFailureReason = STR("Invalid interact door handle.");
				return AI_PlayActionResult_Failure;
			}
			Assert(door->Type == EntityType_Door && "Sanity Check");

			bool shouldOpen = action->Type == AIActionType_OpenDoor;
			if (door->Data.Door.IsOpen != shouldOpen)
			{
				// Start Animation
				if (!door->Data.Door.IsChangingState)
				{
					Game_InteractWithDoor(door->Handle);
				}

				return AI_PlayActionResult_Yield;
			}

			return AI_PlayActionResult_Success;
		}
		break;

		case AIActionType_TurnLightsOn:
		case AIActionType_TurnLightsOff:
		{
			Entity* interact = Entity_Get(action->Target);
			if (interact->Handle == ENTITY_NIL_HANDLE)
			{
				*outFailureReason = STR("Invalid interact target handle.");
				return AI_PlayActionResult_Failure;
			}

			Assert(interact->Type == EntityType_Interact && "Sanity Check");
			Assert(interact->Data.Interact.Type == InteractType_LightSwitch && "Sanity Check");
			
			//interact->Data.Interact.ParamsDynamic[0] = action->Interact.Params[0];
			interact->Data.Interact.ParamsDynamic[0].Bool = action->Type == AIActionType_TurnLightsOn;
			Game_InteractWithLightSwitch(interact->Handle);

			return AI_PlayActionResult_Success;
		}
		break;

		default:
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "AI_PlayAction(): Action Type(%u) isn't implemented.", action->Type);
		}
		break;
	}

	*outFailureReason = STR("Something went wrong.");
	return AI_PlayActionResult_Failure;
}

AI_TickPlanResult AI_TickPlan(EntityHandle entityHandle, String* outFailureReason)
{
	Entity* entity = Entity_Get(entityHandle);
	if (entity->AI.UseStrategy && entity->AI.Strategy.Size < 1)
	{
		return AI_TickPlanResult_NoStrategy;
	}

	AIPlan* plan = entity->AI.Plan;
	if (plan == nullptr)
	{
		return AI_TickPlanResult_NoPlan;
	}

	Assert(plan->ActionCount > 0 && "Sanity Check");
	AIAction* currentAction = &plan->Actions[plan->CurrentAction.Index];

	AI_PlayActionResult result = AI_PlayAction(currentAction, plan, entity, outFailureReason);
	if (result == AI_PlayActionResult_Success)
	{
		u32 index = entity->AI.ActionsPlayed % ENTITY_AI_MAX_RECENT_ACTIONS_COUNT;
		entity->AI.RecentActions[index] = *currentAction;
		entity->AI.ActionsPlayed++;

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

void AI_Update()
{
	AI* ai = (AI*)g_GameMemory.AI;

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* agent = Entity_Get(iterator.Current);
		if (!HAS_FLAGS(agent->Components, EntityComponent_AI) || !agent->AI.IsActive)
		{
			continue;
		}

		if (agent->AI.Goal.Size == 0)
		{
			agent->AI.Goal = STR("Explore all rooms. Then bring all found cardboard boxes into the Office room and drop them there. The lights should be ON for you to do anything in a room. You can lock/unlock doors with keys.");
			//agent->AI.Goal = STR("Explore all rooms. Then bring all found cardboard boxes into the Office room and drop them there.");// You can only pick up and hold ONLY ONE item at a time. The lights should be ON for you to do anything in a room. You can lock/unlock doors with keys.");
			agent->AI.PlanningQuestion = STR("What action should you perform next, in order to achieve stated goal?");
			agent->AI.AssessmentQuestion = STR("Have you already achieved your current goal?");
			agent->AI.IsGoalAchieved = false;
		}

		String failureReason = String{};
		AI_TickPlanResult result = AI_TickPlan(agent->Handle, &failureReason);
		if (result == AI_TickPlanResult_Continue)
		{
			continue;
		}

		// After Goal has been achieved, wait till agent moves to the Player
		if (agent->AI.IsGoalAchieved)
		{
			if (result == AI_TickPlanResult_FinishedPlan)
			{
				agent->AI.IsActive = false;
			}

			continue;
		}

		if (agent->AI.AssessmentConversation)
		{
			LLMConversation* assessmentConversation = (LLMConversation*)agent->AI.AssessmentConversation;
			SDL_LockSpinlock(&assessmentConversation->Lock);
			LLMStage* lastStage = assessmentConversation->Stages.Last;
			if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
			{
				f32 pTrue = lastStage->DecisionOptions.Last->Probability;
				
				if (pTrue >= 0.65f)
				{
					agent->AI.IsGoalAchieved = true;
				}
			}
			SDL_UnlockSpinlock(&assessmentConversation->Lock);
			
			if (agent->AI.IsGoalAchieved)
			{
				if (agent->AI.Plan)
				{
					Pool_Free(ai->PlanPool, agent->AI.Plan);
					agent->AI.Plan = nullptr;
				}

				// Set up 'Move to Player' plan
				{
					World* world = (World*)g_GameMemory.World;

					agent->AI.Plan = (AIPlan*)Pool_Alloc(ai->PlanPool, sizeof(AIPlan));
					MemoryZero(agent->AI.Plan, sizeof(AIPlan));

					agent->AI.Plan->Actions[0].Type = AIActionType_Move;
					agent->AI.Plan->Actions[0].Target = world->Player;
					agent->AI.Plan->ActionCount++;
				}

				Entity* thinkingAnimation = Entity_Get(agent->FirstChild);
				thinkingAnimation->Enabled = false;

				LLMConversation* planningConversation = (LLMConversation*)agent->AI.PlanningConversation;
				SDL_LockSpinlock(&planningConversation->Lock);
				{
					planningConversation->SignalledInteractionEnd = true;
					agent->AI.PlanningConversation = nullptr;
				}
				SDL_UnlockSpinlock(&planningConversation->Lock);

				SDL_LockSpinlock(&assessmentConversation->Lock);
				{
					assessmentConversation->SignalledInteractionEnd = true;
					agent->AI.AssessmentConversation = nullptr;
				}
				SDL_UnlockSpinlock(&assessmentConversation->Lock);

				continue;
			}
		}

		switch (result)
		{
			case AI_TickPlanResult_NoStrategy:
			{
				if (agent->AI.PlanningConversation == nullptr)
				{
					agent->AI.PlanningConversation = LLMPlanner_StartDevisingStrategyFor(agent->Handle);
				}
				else
				{
					LLMConversation* currentConversation = (LLMConversation*)agent->AI.PlanningConversation;
					SDL_LockSpinlock(&currentConversation->Lock);
					LLMStage* lastStage = currentConversation->Stages.Last;
					if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
					{
						agent->AI.Strategy = lastStage->CleanResponse;
						agent->AI.PlanningConversation = nullptr;
					}
					SDL_UnlockSpinlock(&currentConversation->Lock);
				}
			}
			break;

			case AI_TickPlanResult_NoPlan:
			{
				Assert(agent->AI.Plan == nullptr && "Sanity Check");
				if (agent->AI.PlanningConversation == nullptr) // start devising
				{
					agent->AI.PlanningConversation = agent->AI.UseLLMPlanning
						? LLMPlanner_StartDevisingPlanFor(agent->Handle)
						: LLMPlanner_StartDevisingNextAction(agent->Handle);

					Entity* thinkingAnimation = Entity_Get(agent->FirstChild);
					thinkingAnimation->Enabled = true;
				}
				else // tick untill done
				{
					LLMConversation* planningConversation = (LLMConversation*)agent->AI.PlanningConversation;
					SDL_LockSpinlock(&planningConversation->Lock);
					{
						LLMStage* lastStage = planningConversation->Stages.Last;
						if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
						{
							Entity* thinkingAnimation = Entity_Get(agent->FirstChild);
							thinkingAnimation->Enabled = false;

							if (agent->AI.UseLLMPlanning)
							{
								LLMPlanner_ParsingResult result = LLMPlanner_ParseResponse(lastStage->Response);
								agent->AI.Plan = result.Plan;
							}
							else
							{
								Assert(lastStage->DecisionOptions.DecisionType == DecisionType_Choice && "Sanity Check");

								AIPlan* plan = Desicion_ProcessChoiceResults(agent->Handle, &lastStage->DecisionOptions);
								agent->AI.Plan = plan;
							}
						}
						else if (HAS_FLAGS(lastStage->State, LLMStageState_ErrorBit))
						{
							Entity* thinkingAnimation = Entity_Get(agent->FirstChild);
							thinkingAnimation->Enabled = false;

							// Kick Agent Flying
							{
								Physics_ChangeRigidBodyType(agent->Rigidbody.Ptr, &agent->Rigidbody.BodyType, RigidbodyType_Dynamic);
								Physics_SetVelocity(agent->Rigidbody.Ptr, glm::vec3(16.0f, 4.5f, 1.5f));
							}

							agent->AI.IsActive = false;
						}
					}
					SDL_UnlockSpinlock(&planningConversation->Lock);
				}
			}
			break;

			case AI_TickPlanResult_FinishedPlan:
			case AI_TickPlanResult_FailedAction:
			{
				Assert(agent->AI.Plan != nullptr && "Sanity Check");
				
				LLMConversation* planningConversation = (LLMConversation*)agent->AI.PlanningConversation;
				Assert(planningConversation != nullptr);

				if (agent->AI.UseLLMPlanning)
				{
					String planningPrompt = String{};

					bool finishedPlan = result == AI_TickPlanResult_FinishedPlan;
					if (finishedPlan)
					{
						planningPrompt = LLMPlanner_PreparePlanPrompt(agent->Handle, String{}, true, nullptr, String{});
					}
					else
					{
						AIAction* failedAction = agent->AI.Plan->Actions + agent->AI.Plan->CurrentAction.Index;
						planningPrompt = LLMPlanner_PreparePlanPrompt(agent->Handle, String{}, false, failedAction, failureReason);
					}
					
					LLM_Conversation_AppendStage(planningConversation, STR("Planning"), planningPrompt, LLMRole_User, LLMStageFlags_None);
					LLM_Conversation_AppendStage(planningConversation, STR("Formalizing"), g_FormalizationPrompt, LLMRole_User, LLMStageFlags_Grammar);
				}
				else
				{
					LLMPlanner_GetAgentActions_Result actions = LLMPlanner_GetAgentActions(agent->Handle);
						
					String state = LLMPlanner_SerializeWorldModelForDecisionChoice_JSON(agent->Handle, &actions.UnavailableActions);
						
					DecisionOptionList options = LLMPlanner_GetOptionsFromActions(agent->Handle, &actions.AvailableActions);

					LLM_Conversation_AppendStageDecisionChoice(planningConversation, STR("Decision Making"), state, agent->AI.PlanningQuestion, &options);
				}

				if (agent->AI.AssessmentConversation == nullptr)
				{
					LLMConversation* assessmentConversation = LLM_Conversation_Create(1.0f, true, false, true);
					{
						DecisionOptionList noulOptions = {};
						noulOptions.DecisionType = DecisionType_Noul;
						Desicion_AddOption(&noulOptions, STR("A"), STR("false"), String{}, nullptr);
						Desicion_AddOption(&noulOptions, STR("B"), STR("true"), String{}, nullptr);

						String state = LLMPlanner_SerializeWorldModelForDecisionChoice_JSON(agent->Handle, nullptr);

						LLM_Conversation_AppendStageDecisionChoice(assessmentConversation, STR("Goal Assessment"), state, agent->AI.AssessmentQuestion, &noulOptions);
					}

					assessmentConversation->Next = (LLMConversation*)agent->AI.History;
					agent->AI.History = assessmentConversation;

					LLM_SubmitConversation(assessmentConversation);

					agent->AI.AssessmentConversation = assessmentConversation;
				}
				else
				{
					LLMConversation* assessmentConversation = (LLMConversation*)agent->AI.AssessmentConversation;

					DecisionOptionList noulOptions = {};
					noulOptions.DecisionType = DecisionType_Noul;
					Desicion_AddOption(&noulOptions, STR("A"), STR("false"), String{}, nullptr);
					Desicion_AddOption(&noulOptions, STR("B"), STR("true"), String{}, nullptr);

					String state = LLMPlanner_SerializeWorldModelForDecisionChoice_JSON(agent->Handle, nullptr);

					LLM_Conversation_AppendStageDecisionChoice(assessmentConversation, STR("Goal Assessment"), state, agent->AI.AssessmentQuestion, &noulOptions);
				}

				Entity* thinkingAnimation = Entity_Get(agent->FirstChild);
				thinkingAnimation->Enabled = true;

				Pool_Free(ai->PlanPool, agent->AI.Plan);
				agent->AI.Plan = nullptr;
			}
			break;

			default:
				break;
		}
	}
}

String AIActionType_ToString(AIActionType type)
{
	String result = String{};

	switch (type)
	{
	case AIActionType_Idle:
		result = STR("Idle");
		break;
	case AIActionType_Move:
		result = STR("Move");
		break;
	case AIActionType_TakeProp:
		result = STR("TakeProp");
		break;
	case AIActionType_DropProp:
		result = STR("DropProp");
		break;
	case AIActionType_LockDoor:
		result = STR("LockDoor");
		break;
	case AIActionType_UnlockDoor:
		result = STR("UnlockDoor");
		break;
	case AIActionType_OpenDoor:
		result = STR("OpenDoor");
		break;
	case AIActionType_CloseDoor:
		result = STR("CloseDoor");
		break;
	case AIActionType_TurnLightsOn:
		result = STR("TurnLightsOn");
		break;
	case AIActionType_TurnLightsOff:
		result = STR("TurnLightsOff");
		break;
	default:
		result = STR("INVALID");
		SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Tried to get name of an invalid AIActionType: %u", type);
		break;
	}

	return result;
}