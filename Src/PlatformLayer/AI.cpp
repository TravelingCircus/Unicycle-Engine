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

	ai->GoalAssessmentThreshold = 0.5f;
}

static void WorldModel_ModelEntity(EntityHandle entityHandle, EntityModelData* outData)
{
	Entity* entity = Entity_Get(entityHandle);

	outData->Position = glm::vec3(entity->WorldTRS[3]);

	switch (entity->Type)
	{
	case EntityType_Agent:
	{
		outData->Agent.IsAlive = entity->Alive;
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
					|| entity->Type == EntityType_Agent)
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

static AI_PlayActionResult AI_PlayAction(AIAction* action, AIPlan* plan, Entity* agent, String* outFailureReason)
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
			glm::vec3 agentPosition = agent->WorldTRS[3];

			switch (plan->CurrentAction.State)
			{
			case 0: // Init
			{
				Entity* target = Entity_Get(action->Target);

				glm::vec3 targetPosition = glm::vec3(target->WorldTRS[3].x, 0, target->WorldTRS[3].z);

				if (target->Type == EntityType_Room)
				{
					EntityHandle agentRoom = Entity_FindRoom(glm::vec2(agent->WorldTRS[3].x, agent->WorldTRS[3].z));

					bool canMove = false;

					// Depth 1 DFS 'target room -> agent' path search
					for EachIndex(i, target->Data.Room.DoorsCount)
					{
						bool foundPathToAgentRoom = false;

						Entity* targetRoomDoor = Entity_Get(target->Data.Room.Doors[i]);
						if (targetRoomDoor->Data.Door.IsOpen)
						{
							Entity* roomOppositeToTarget = target->Handle == targetRoomDoor->Data.Door.RoomA
								? Entity_Get(targetRoomDoor->Data.Door.RoomB)
								: Entity_Get(targetRoomDoor->Data.Door.RoomA);

							if (roomOppositeToTarget->Handle == agentRoom)
							{
								foundPathToAgentRoom = true;
							}
							else
							{
								for EachIndex(j, roomOppositeToTarget->Data.Room.DoorsCount)
								{
									Entity* oppositeRoomDoor = Entity_Get(roomOppositeToTarget->Data.Room.Doors[j]);
									if (oppositeRoomDoor->Data.Door.IsOpen)
									{
										Entity* roomOppositeToOpposite = roomOppositeToTarget->Handle == oppositeRoomDoor->Data.Door.RoomA
											? Entity_Get(oppositeRoomDoor->Data.Door.RoomB)
											: Entity_Get(oppositeRoomDoor->Data.Door.RoomA);

										if (roomOppositeToOpposite->Handle == agentRoom)
										{
											foundPathToAgentRoom = true;
											break;
										}
									}
								}
							}
						}

						if (foundPathToAgentRoom)
						{
							Entity* doorParent = Entity_Get(targetRoomDoor->Parent);
							glm::vec4 offset = target->Handle == targetRoomDoor->Data.Door.RoomA
								? glm::vec4(targetRoomDoor->Data.Door.OffMeshLinkA, 1)
								: glm::vec4(targetRoomDoor->Data.Door.OffMeshLinkB, 1);
							targetPosition = doorParent->WorldTRS * offset;
							
							canMove = true;
							break;
						}
					}

					if (!canMove)
					{
						*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Can't go to the %S room. Doors are closed!", target->Name);
						return AI_PlayActionResult_Failure;
					}
				}
				else if (target->Type == EntityType_Interact)
				{
					Entity* interact = target;
					if (interact->Data.Interact.Type == InteractType_Door)
					{
						EntityHandle agentRoom = Entity_FindRoom(glm::vec2(agent->WorldTRS[3].x, agent->WorldTRS[3].z));

						Entity* door = Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity);

						// Find player-facing room which contains the door
						EntityHandle roomWithDoorHandle = ENTITY_NIL_HANDLE;
						{
							EntityHandle rooms[2] = { door->Data.Door.RoomA, door->Data.Door.RoomB };
							for EachIndex(r, 2)
							{
								Entity* room = Entity_Get(rooms[r]);

								if (room->Handle == agentRoom)
								{
									roomWithDoorHandle = room->Handle;
									break;
								}
								
								bool foundPathToAgentRoom = false;

								for EachIndex(i, room->Data.Room.DoorsCount)
								{
									Entity* roomDoor = Entity_Get(room->Data.Room.Doors[i]);
									if (roomDoor == door)
									{
										continue;
									}

									if (roomDoor->Data.Door.IsOpen)
									{
										Entity* oppositeRoom = room->Handle == roomDoor->Data.Door.RoomA
											? Entity_Get(roomDoor->Data.Door.RoomB)
											: Entity_Get(roomDoor->Data.Door.RoomA);

										if (oppositeRoom->Handle == agentRoom)
										{
											foundPathToAgentRoom = true;
										}
										else
										{
											for EachIndex(j, oppositeRoom->Data.Room.DoorsCount)
											{
												Entity* oppositeRoomDoor = Entity_Get(oppositeRoom->Data.Room.Doors[j]);
												if (oppositeRoomDoor->Data.Door.IsOpen)
												{
													Entity* roomOppositeToOpposite = oppositeRoom->Handle == oppositeRoomDoor->Data.Door.RoomA
														? Entity_Get(oppositeRoomDoor->Data.Door.RoomB)
														: Entity_Get(oppositeRoomDoor->Data.Door.RoomA);

													if (roomOppositeToOpposite->Handle == agentRoom)
													{
														foundPathToAgentRoom = true;
														break;
													}
												}
											}
										}
									}

									if (foundPathToAgentRoom)
									{
										break;
									}
								}
								
								if (foundPathToAgentRoom)
								{
									roomWithDoorHandle = room->Handle;
									break;
								}
							}
						}
						
						Entity* roomWithDoor = Entity_Get(roomWithDoorHandle);
						if (roomWithDoor->Handle != ENTITY_NIL_HANDLE)
						{
							glm::vec4 offset = roomWithDoor->Handle == door->Data.Door.RoomA
								? glm::vec4(door->Data.Door.OffMeshLinkA, 1)
								: glm::vec4(door->Data.Door.OffMeshLinkB, 1);
							targetPosition = interact->WorldTRS * offset;
						}
						else
						{
							*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Can't go to the Door [%u]. Doors on path are closed!", target->Handle);
							return AI_PlayActionResult_Failure;
						}
					}
				}
				else if (target->Type == EntityType_Player
					|| target->Type == EntityType_Agent
					|| target->Type == EntityType_Prop)
				{
					EntityHandle agentRoomHandle = Entity_FindRoom(glm::vec2(agent->WorldTRS[3].x, agent->WorldTRS[3].z));
					EntityHandle targetRoomHandle = Entity_FindRoom(glm::vec2(target->WorldTRS[3].x, target->WorldTRS[3].z));

					glm::vec3 directionFromTarget = glm::vec3(0);
					if (targetRoomHandle == agentRoomHandle)
					{
						directionFromTarget = agent->WorldTRS[3] - target->WorldTRS[3];
					}
					else
					{
						Entity* targetRoom = Entity_Get(targetRoomHandle);

						Entity* doorBetweenRooms = nullptr;
						bool targetRoomConnectedToAgentRoom = false;
						for (i32 i = 0; i < targetRoom->Data.Room.DoorsCount; i++)
						{
							Entity* door = Entity_Get(targetRoom->Data.Room.Doors[i]);

							if (door->Data.Door.RoomA == agentRoomHandle
								|| door->Data.Door.RoomB == agentRoomHandle)
							{
								doorBetweenRooms = door;
								targetRoomConnectedToAgentRoom = true;
								break;
							}
						}

						if (targetRoomConnectedToAgentRoom)
						{
							Entity* doorParent = Entity_Get(doorBetweenRooms->Parent);

							glm::vec4 doorExit = targetRoom->Handle == doorBetweenRooms->Data.Door.RoomA
								? doorParent->WorldTRS * glm::vec4(doorBetweenRooms->Data.Door.OffMeshLinkA, 1)
								: doorParent->WorldTRS * glm::vec4(doorBetweenRooms->Data.Door.OffMeshLinkB, 1);
							directionFromTarget = doorExit - target->WorldTRS[3];
						}
						else
						{
							directionFromTarget = (target->WorldTRS * glm::vec4(0, 0, 1, 1)) - target->WorldTRS[3];
						}
					}

					directionFromTarget = glm::normalize(directionFromTarget);
					targetPosition += directionFromTarget;
				}

				Navigation_FreePath(&agent->AI.CurrentPath);
				agent->AI.CurrentPath = Navigation_FindPath(agentPosition, targetPosition);
				agent->AI.CurrentPathPoint = 1;

				plan->CurrentAction.State = 1;
				return AI_PlayActionResult_Yield;
			}
			break;

			case 1: // Loop
			{
				if (agent->AI.CurrentPathPoint == agent->AI.CurrentPath.Count)
				{
					// Finish Wandering
					Physics_SetVelocity(agent->Rigidbody.Ptr, glm::vec3(0.0f, 0.0f, 0.0f));

					return AI_PlayActionResult_Success;
				}
				else
				{
					glm::vec3 currentPathPoint = agent->AI.CurrentPath.Positions[agent->AI.CurrentPathPoint];
					glm::vec3 pathToPoint = currentPathPoint - agentPosition;
					f32 distanceToPoint = glm::length(pathToPoint);

					if (distanceToPoint <= AI_MOVE_DISTANCE_THRESHOLD)
					{
						// Next path point
						agent->AI.CurrentPathPoint++;
					}
					else
					{
						// Move towards current path point
						glm::vec3 direction = glm::normalize(pathToPoint);
						glm::vec3 velocity = direction * agent->MoveSpeed;
						Physics_SetVelocity(agent->Rigidbody.Ptr, velocity);
					}

					glm::vec3 finalPathPoint = agent->AI.CurrentPath.Positions[agent->AI.CurrentPath.Count - 1];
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
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to take NIL prop", STR_ARG(agent->Name), agent->Handle);

				*outFailureReason = STR("Invalid prop handle.");
				return AI_PlayActionResult_Failure;
			}

			if (agent->HeldProp == prop->Handle)
			{
				// Already holding that prop OR completed picking it up
				return AI_PlayActionResult_Success;
			}
			else if (agent->HeldProp != ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to take " STR_FMT " [%u] prop while already holding the prop " STR_FMT " [%u]",
					STR_ARG(agent->Name), agent->Handle, STR_ARG(Entity_Get(agent->HeldProp)->Name), agent->HeldProp, STR_ARG(prop->Name), prop->Handle);

				Entity* heldProp = Entity_Get(agent->HeldProp);
				*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Already holding a prop %S [%u].", heldProp->Name, heldProp->Handle);
				return AI_PlayActionResult_Failure;
			}

			if (prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to take entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(agent->Name), agent->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(prop->Type)));

				*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Can't take entity of type %S! Only entities of Prop type are allowed to be picked up!", EntityType_ToString(prop->Type));
				return AI_PlayActionResult_Failure;
			}

			// NOTE(yarik): At this point, we just have started or are picking up a prop

			// Start Animation
			if (!prop->Data.Prop.IsAnimating)
			{
				Game_TakeProp(agent->Handle, prop->Handle);
			}

			return AI_PlayActionResult_Yield;
		}
		break;

		case AIActionType_DropProp:
		{
			Entity* prop = Entity_Get(agent->HeldProp);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to drop prop while holding nothing.",
					STR_ARG(agent->Name), agent->Handle);

				return AI_PlayActionResult_Success;
			}

			if (prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] dropped entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(agent->Name), agent->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(agent->Type)));
			}

			Game_DropProp(agent->Handle);
			return AI_PlayActionResult_Success;
		}
		break;

		case AIActionType_PackBox:
		{
			Entity* prop = Entity_Get(action->Target);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to pack NIL prop", STR_ARG(agent->Name), agent->Handle);

				*outFailureReason = STR("Invalid prop handle.");
				return AI_PlayActionResult_Failure;
			}
			if (prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to pack entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(agent->Name), agent->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(prop->Type)));

				*outFailureReason = Str_Format(g_GameMemory.FrameArena, "Can't pack entity of type %S! Only entities of Prop type are allowed to be packed into boxes!", EntityType_ToString(prop->Type));
				return AI_PlayActionResult_Failure;
			}

			Entity* box = Entity_Get(agent->HeldProp);
			if (box->Handle == ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] isn't holding any box", STR_ARG(agent->Name), agent->Handle);

				*outFailureReason = STR("Invalid box handle");
				return AI_PlayActionResult_Failure;
			}
			if (box->Type != EntityType_Prop && box->Data.Prop.Type != PropType_CardboardBox)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to pack a prop while not holding a box!", STR_ARG(agent->Name), agent->Handle);

				*outFailureReason = STR("Aren't holding any box");
				return AI_PlayActionResult_Failure;
			}

			if (box->Data.Prop.CardboardBox.ContainedProp == prop->Handle)
			{
				// Prop already packed into the box OR completed packing it
				return AI_PlayActionResult_Success;
			}
			else if (box->Data.Prop.CardboardBox.ContainedProp != ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to pack " STR_FMT " [%u] prop into box " STR_FMT " [%u], which already contains a prop",
					STR_ARG(agent->Name), agent->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(box->Name), box->Handle);

				Entity* containedProp = Entity_Get(box->Data.Prop.CardboardBox.ContainedProp);
				*outFailureReason = Str_Format(g_GameMemory.FrameArena, "The box already contains a prop %S [%u].", containedProp->Name, containedProp->Handle);
				return AI_PlayActionResult_Failure;
			}

			// NOTE(yarik): At this point, we just have started or are in progress of packing the prop

			// Start Animation
			if (!prop->Data.Prop.IsAnimating)
			{
				Game_PackBox(box->Handle, prop->Handle);
			}

			return AI_PlayActionResult_Yield;
		}
		break;

		case AIActionType_UnpackBox:
		{
			Entity* box = Entity_Get(agent->HeldProp);
			if (box->Handle == ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to unpack a box while holding nothing.",
					STR_ARG(agent->Name), agent->Handle);

				return AI_PlayActionResult_Success;
			}

			if (box->Type != EntityType_Prop && box->Data.Prop.Type != PropType_CardboardBox)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to unpack entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(agent->Name), agent->Handle, STR_ARG(box->Name), box->Handle, STR_ARG(EntityType_ToString(agent->Type)));
				
				return AI_PlayActionResult_Failure;
			}

			if (box->Data.Prop.CardboardBox.ContainedProp == ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to unpack empty box",
					STR_ARG(agent->Name), agent->Handle);
				
				return AI_PlayActionResult_Success;
			}

			Game_UnpackBox(box->Handle);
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
				if (agent->HeldProp == ENTITY_NIL_HANDLE)
				{
					*outFailureReason = STR("Agent doesn't hold any key.");
					return AI_PlayActionResult_Failure;
				}
			
				Entity* key = Entity_Get(agent->HeldProp);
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

#if 1
			// Destroy key
			Entity* key = Entity_Get(agent->HeldProp);
			Game_DropProp(agent->Handle);
			Entity_Remove(key->Handle);
#endif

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
		if (!HAS_FLAGS(agent->Components, EntityComponentFlags_AI) || !agent->AI.IsActive)
		{
			continue;
		}

		// Tick Agent Plan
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
				Pool_Free(ai->PlanPool, agent->AI.Plan);
				agent->AI.Plan = nullptr;

				agent->AI.IsActive = false;
			}

			continue;
		}

		if (agent->AI.Goal.Size == 0)
		{
			continue;
		}

		// Check Goal Assessment Completion
		if (agent->AI.AssessmentConversation)
		{
			LLMConversation* assessmentConversation = (LLMConversation*)agent->AI.AssessmentConversation;
			SDL_LockSpinlock(&assessmentConversation->Lock);
			LLMStage* lastStage = assessmentConversation->Stages.Last;
			if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
			{
				f32 pTrue = lastStage->DecisionOptions.Last->Probability;
				
				if (pTrue >= ai->GoalAssessmentThreshold)
				{
					agent->AI.IsGoalAchieved = true;
					agent->AI.Goal = String{};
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

					// NOTE(yarik): Kostyl for the case, when agent assesses goal as achieved, after picking up a carried box
					if (agent->HeldProp != ENTITY_NIL_HANDLE)
					{
						agent->AI.Plan->Actions[agent->AI.Plan->ActionCount].Type = AIActionType_DropProp;
						agent->AI.Plan->ActionCount++;
					}

					agent->AI.Plan->Actions[agent->AI.Plan->ActionCount].Type = AIActionType_Move;
					agent->AI.Plan->Actions[agent->AI.Plan->ActionCount].Target = world->Player;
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
						planningPrompt = LLMPlanner_PreparePlanPrompt(agent->Handle, true, nullptr, String{});
					}
					else
					{
						AIAction* failedAction = agent->AI.Plan->Actions + agent->AI.Plan->CurrentAction.Index;
						planningPrompt = LLMPlanner_PreparePlanPrompt(agent->Handle, false, failedAction, failureReason);
					}
					
					LLM_Conversation_AppendStage(planningConversation, STR("Planning"), planningPrompt, LLMRole_User, LLMStageFlags_None);
					LLM_Conversation_AppendStage(planningConversation, STR("Formalizing"), g_FormalizationPrompt, LLMRole_User, LLMStageFlags_Grammar);
				}
				else
				{
					LLMPlanner_AddActionPlanningStage(planningConversation, agent->Handle);
				}

				if (agent->AI.AssessmentConversation == nullptr)
				{
					LLMConversation* assessmentConversation = LLM_Conversation_Create(1.0f, true, false, true);
					LLMPlanner_AddGoalAssessmentStage(assessmentConversation, agent->Handle);

					assessmentConversation->Next = (LLMConversation*)agent->AI.History;
					agent->AI.History = assessmentConversation;

					LLM_SubmitConversation(assessmentConversation);

					agent->AI.AssessmentConversation = assessmentConversation;
				}
				else
				{
					LLMConversation* assessmentConversation = (LLMConversation*)agent->AI.AssessmentConversation;

					bool canStartNewAssessment = false;
					SDL_LockSpinlock(&assessmentConversation->Lock);
					LLMStage* lastStage = assessmentConversation->Stages.Last;
					if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
					{
						canStartNewAssessment = true;
					}
					SDL_UnlockSpinlock(&assessmentConversation->Lock);

					if (canStartNewAssessment)
					{
						LLMPlanner_AddGoalAssessmentStage(assessmentConversation, agent->Handle);
					}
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
	case AIActionType_PackBox:
		result = STR("PackBox");
		break;
	case AIActionType_UnpackBox:
		result = STR("UnpackBox");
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