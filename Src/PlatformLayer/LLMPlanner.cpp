#include "LLMPlanner.h"
#include "LLM.h"
#include "Entity.h"
#include "Physics.h"
#include "Rendering.h"
#include "Navigation.h"
#include "Serialization.h"

#include <SDL3/SDL.h>

//"First of all, check previous recap and actual world model. Understand what have changed since last planning.\n"
//"Produce a short text recap of what has happened so far, what changed and what's current status.\n"

const char* g_RawSystemPrompt =
"You are an NPC in a 2d top down action game. You will be given the state of the world as seen by you. Entity IDs are given in square braces []. Never refer to entities that weren't mentioned before.\n\n"

"Write a Plan consisting of up to 10 actions.\n"
"The goal of the Plan should be to find Hallway and move all props from Lab1 into Hallway.\n"
"You don't have to achieve the goal within the given number of actions, these are just the next steps. You will later be allowed to continue from where you left off.\n"
"Important: Before adding an action to the list, ask yourself if all preconditions are fulfilled. If no, pick an action to fulfill them and repeat the question.\n"
"You are not allowed to use actions whose preconditions aren't fulfilled!\n"
"Evaluate the given goals critically. After each action, think about how it changes the world state.\n\n"

"Available actions, their preconditions:\n"
"- GoTo (entityID target_entity). Preconditions: the target entity has to be reachable without going through closed doors.\n"
"- Idle (float duration_seconds). Preconditions: none.\n"
"- Interact (entityID interactable). Preconditions: you are standing near the interactable entity.\n"
"- TakeProp (entityID prop). Preconditions: you are standing near the prop, you aren't already holding a prop.\n"
"- DropProp. Preconditions: you are holding a prop.\n\n"

"Additional rules:\n"
"Important: Pay attention to your current room, which is stated in the world model section as first of the rooms!\n\n"
"In order to move a prop, you should take the prop, go to the desired location and then drop the prop. You can only move one prop at a time.\n\n"

"Finally, output the confirmed actions into a neat list."
;

const char* g_RawFormalizationPrompt =
"Now formalize the planned actions one by one.\n"
;

extern GameMemory g_GameMemory;

void LLMPlanner_Init(GameMemory* gameMemory)
{
	LLMPlanner* planner = ALLOC(gameMemory->PermanentArena, LLMPlanner, 1);
	gameMemory->LLMPlanner = planner;
	*planner = LLMPlanner{};

	planner->PlanPool = Pool_InitAllocator(
		Wrap(AllocatorType_Arena, gameMemory->PermanentArena),
		sizeof(AIPlan), 32);

	planner->ModelNodePool = Pool_InitAllocator(
		Wrap(AllocatorType_Arena, gameMemory->PermanentArena),
		sizeof(ModelNode), 512);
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

void LLMPlanner_UpdateObservations(EntityHandle agentHandle)
{
	Entity* agent = Entity_Get(agentHandle);
	if (agent->Handle == ENTITY_NIL_HANDLE)
	{
		return;
	}

	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	WorldModel* worldModel = &agent->AI.WorldModel;

	f32 timestampSeconds = SDL_GetTicks() / 1000.0f;
	
	// Check if the agent has moved to another room
	Entity* foundRoom = Entity_Get(Entity_FindRoom(agentHandle));
	bool roomChanged =
		(worldModel->CurrentRoom != nullptr && foundRoom->Handle != ENTITY_NIL_HANDLE && worldModel->CurrentRoom->Room.Handle != foundRoom->Handle)
		|| (worldModel->CurrentRoom == nullptr && foundRoom->Handle != ENTITY_NIL_HANDLE);
	if (roomChanged)
	{
		// Try to find entred room in the list of known rooms
		ModelNode* roomNode = worldModel->RoomList;
		while (roomNode != nullptr && roomNode->Room.Handle != foundRoom->Handle)
		{
			roomNode = roomNode->Room.Next;
		}

		// If not found, add a new room to the list
		if (roomNode == nullptr || roomNode->Room.Handle != foundRoom->Handle)
		{
			roomNode = (ModelNode*)Pool_Alloc(planner->ModelNodePool, sizeof(ModelNode));
			*roomNode = ModelNode{};
			roomNode->Room.Handle = foundRoom->Handle;
			roomNode->Room.Visited = true;

			roomNode->Room.Next = worldModel->RoomList;
			worldModel->RoomList = roomNode;
		}

		worldModel->CurrentRoom = roomNode;
	}

	if (worldModel->CurrentRoom != nullptr)
	{
		// WISDOM(nashik): 
		//	Here we try to observe the entities within the current room. It goes smth like this:
		// 1. Make a DLL of all (real) entities in the room (this step could be removed later by introducing a separate data structure).			   
		// 2. Go through known entities and check for inconsistensies, each time removing the entity from the list of real entities.				
		//   2.1. If model entity isn't present in the "real" list, it was removed
		//   2.2. If there is an inconsistency, the old state of the model entity is copied and preserved to be deleted after the next replanning.			     
		// 3. All the entities still left in the "real" list are new.
		// 4. Remove Current Room's new entities from other rooms.
		
		Marker tempMarker = Arena_Marker(g_GameMemory.FrameArena);

		worldModel->CurrentRoom->Timestamp = timestampSeconds;
		
		struct EntityNode
		{
			EntityHandle Handle;
			EntityNode* Next;
			EntityNode* Prev;
		};

		EntityNode realListSentinel{};
		realListSentinel.Handle = ENTITY_NIL_HANDLE;
		realListSentinel.Next = &realListSentinel;
		realListSentinel.Prev = &realListSentinel;

		// Step 1
		EntityNode* realList = &realListSentinel; 
		{
			// Add Current Room's doors' interacts to real list
			Entity* currentRoom = Entity_Get(worldModel->CurrentRoom->Room.Handle);
			for (i32 i = 0; i < currentRoom->Data.Room.DoorsCount; i++)
			{
				Entity* door = Entity_Get(currentRoom->Data.Room.Doors[i]);
				EntityHandle interactHandle = door->Data.Door.InteractHandle;

				EntityNode* node = ALLOC(g_GameMemory.FrameArena, EntityNode, 1);
				node->Handle = interactHandle;

				// dll insert after sentinel
				node->Prev = realList;
				node->Next = realList->Next;
				realList->Next->Prev = node;
				realList->Next = node;
			}

			EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
			while (Entity_IteratorNext(&iterator))
			{
				Entity* entity = Entity_Get(iterator.Current);

				// NOTE(yarik): Do not add Doors to realList. They are already stored in a Room's Data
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
					
					// dll insert after sentinel
					node->Prev = realList;
					node->Next = realList->Next;
					realList->Next->Prev = node;
					realList->Next = node;
				}
			}
		}

		// Step 2
		{
			ModelNode* modelEntity = worldModel->CurrentRoom->Room.Entities;
			while (modelEntity != nullptr)
			{
				// capture these before the removal branch (below) potentially
				// rewrites modelEntity->Entity.Next to link into RemovedEntities.
				ModelNode* nextModelEntity = modelEntity->Entity.Next;
				bool isLastNode = (nextModelEntity == worldModel->CurrentRoom->Room.Entities);

				modelEntity->Timestamp = timestampSeconds;

				// Step 2.1
				Entity* realEntity = Entity_Get(ENTITY_NIL_HANDLE);
				EntityNode* realEntityNode = realList->Next;
				{
					while (realEntityNode != realList)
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
					modelEntity->Entity.Prev->Entity.Next = modelEntity->Entity.Next;
					modelEntity->Entity.Next->Entity.Prev = modelEntity->Entity.Prev;
					if (modelEntity == worldModel->CurrentRoom->Room.Entities)
					{
						// only clear the list if this was the sole remaining node;
						// otherwise hand the head off to its neighbor.
						worldModel->CurrentRoom->Room.Entities = nextModelEntity != modelEntity
							? nextModelEntity
							: nullptr;
					}

					// TODO(yarik): Use DLL instead of SLL? Why?
					modelEntity->Entity.Next = worldModel->CurrentRoom->Room.RemovedEntities;
					worldModel->CurrentRoom->Room.RemovedEntities = modelEntity;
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
						ModelNode* old = (ModelNode*)Pool_Alloc(planner->ModelNodePool, sizeof(ModelNode));
						*old = *modelEntity;
						modelEntity->Entity.Old = old;
						modelEntity->Entity.Changed = true;
						modelEntity->Entity.Data = newModelEntityData;
					}

					// dll remove
					realEntityNode->Prev->Next = realEntityNode->Next;
					realEntityNode->Next->Prev = realEntityNode->Prev;
				}

				if (isLastNode)
				{
					break;
				}

				modelEntity = nextModelEntity;
			}
		}

		// If there are any entities left
		if (realList->Next != realList)
		{
			// NOTE(yarik): At this point, realList only contains entities that are new for the current room.
			
			// Step 3
			{
				EntityNode* node = realList->Next;
				while (node != realList)
				{
					ModelNode* newEntityModel = (ModelNode*)Pool_Alloc(planner->ModelNodePool, sizeof(ModelNode));
					MemoryZero(newEntityModel, sizeof(ModelNode));

					newEntityModel->Timestamp = timestampSeconds;
					newEntityModel->Entity.Changed = true;
					newEntityModel->Entity.Handle = node->Handle;
					WorldModel_ModelEntity(node->Handle, &newEntityModel->Entity.Data);

					if (worldModel->CurrentRoom->Room.Entities == nullptr)
					{
						newEntityModel->Entity.Prev = newEntityModel;
						newEntityModel->Entity.Next = newEntityModel;
						worldModel->CurrentRoom->Room.Entities = newEntityModel;
					}
					else
					{
						ModelNode* sentinel = worldModel->CurrentRoom->Room.Entities;
						newEntityModel->Entity.Prev = sentinel;
						newEntityModel->Entity.Next = sentinel->Entity.Next;
						sentinel->Entity.Next->Entity.Prev = newEntityModel;
						sentinel->Entity.Next = newEntityModel;
					}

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

					ModelNode* entityNode = roomNode->Room.Entities;
					while (entityNode != nullptr)
					{
						// capture these before the removal branch (below) potentially
						// rewrites modelEntity->Entity.Next to link into RemovedEntities.
						ModelNode* nextEntityNode = entityNode->Entity.Next;
						bool isLastNode = (nextEntityNode == roomNode->Room.Entities);

						EntityNode* entityToRemoveNode = realList->Next;
						{
							while (entityToRemoveNode != realList)
							{
								if (entityToRemoveNode->Handle == entityNode->Entity.Handle)
								{
									Entity* entity = Entity_Get(entityToRemoveNode->Handle);
									if (!(entity->Type == EntityType_Interact && entity->Data.Interact.Type == InteractType_Door))
									{
										entityNode->Entity.Changed = true;
										entityNode->Entity.Prev->Entity.Next = entityNode->Entity.Next;
										entityNode->Entity.Next->Entity.Prev = entityNode->Entity.Prev;
										if (entityNode == roomNode->Room.Entities)
										{
											// only clear the list if this was the sole remaining node;
											// otherwise hand the head off to its neighbor.
											roomNode->Room.Entities = nextEntityNode != entityNode
												? nextEntityNode
												: nullptr;
										}

										entityNode->Entity.Next = roomNode->Room.RemovedEntities;
										roomNode->Room.RemovedEntities = entityNode;
										break;
									}
								}

								entityToRemoveNode = entityToRemoveNode->Next;
							}
						}

						if (isLastNode)
						{
							break;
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

String LLMPlanner_PreparePrompt(EntityHandle entityHandle, AIAction* failedAction, String failureReason)
{
	Entity* entity = Entity_Get(entityHandle);
	WorldModel* worldModel = &entity->AI.WorldModel;

	u64 allocatedAtStart = g_GameMemory.FrameArena->Allocated;

	String prompt = String{};

	// Failed Action Description
	if (failedAction != nullptr)
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "Replanning Reason: %S Action did fail.\n", AIActionType_ToString(failedAction->Type));
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Reason of failure: %S\n\n", prompt, failureReason);
	}

#if 0
	// Recap
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "Previous Recap: %S\n", entity->AI.Recap);
	}
#endif

	// Self Info
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Self Info:\n", prompt);
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Name: %S [%u]\n", prompt, entity->Name, entity->Handle);

		Entity* heldProp = Entity_Get(entity->HeldProp);
		String heldPropName = heldProp->Handle == ENTITY_NIL_HANDLE ? STR("None") : heldProp->Name;
		u32 heldPropHandle = heldProp->Handle == ENTITY_NIL_HANDLE ? 0 : heldProp->Handle;
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Holding Prop: %S [%u]\n", prompt, heldPropName, heldPropHandle);
	}
	
	// World Model
	prompt = Str_Format(g_GameMemory.FrameArena, "%S\n" "World Model:\nRooms:\n\n", prompt);

	// Start with Current Room, so it will always be first in the list
	bool firstIteration = true;
	ModelNode* roomNode = worldModel->CurrentRoom;
	while (roomNode != nullptr)
	{
		Entity* room = Entity_Get(roomNode->Room.Handle);

		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "%S [%u]:\n", prompt, room->Name, room->Handle);
		
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Status: %S\n", prompt, roomNode == worldModel->CurrentRoom ? STR("Current") : roomNode->Room.Visited ? STR("Visited") : STR("Not Visited"));

		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Connections:\n", prompt);
		for (i32 i = 0; i < room->Data.Room.DoorsCount; i++)
		{
			Entity* door = Entity_Get(room->Data.Room.Doors[i]);

			Assert((room->Handle == door->Data.Door.RoomA || room->Handle == door->Data.Door.RoomB) && "Sanity Check");
			Entity* oppositeRoom = Entity_Get(room->Handle == door->Data.Door.RoomA ? door->Data.Door.RoomB : door->Data.Door.RoomA);

			prompt = Str_Format(g_GameMemory.FrameArena, "%S" "%S [%u]: %S %S [%u]\n",
				prompt, oppositeRoom->Name, oppositeRoom->Handle,
				door->Data.Door.IsOpen ? STR("Open") : STR("Closed"), door->Data.Door.Type == DoorType_Default ? STR("Door") : STR("Rat Door"), door->Data.Door.InteractHandle);
		}

		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Entities:\n", prompt);

		ModelNode* roomEntityNode = roomNode->Room.Entities;
		while (roomEntityNode != nullptr)
		{
			Entity* roomEntity = Entity_Get(roomEntityNode->Entity.Handle);

			prompt = Str_Format(g_GameMemory.FrameArena, "%S" "%S [%u]:\n", prompt, roomEntity->Name, roomEntity->Handle);
			
			prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Type: %S\n", prompt, EntityType_ToString(roomEntity->Type));

			switch (roomEntity->Type)
			{
				case EntityType_Scientist:
				{
					prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Status: %S\n", prompt, roomEntityNode->Entity.Data.Scientist.IsAlive ? STR("Alive") : STR("Dead"));
				}
				break;

				case EntityType_Interact:
				{
					prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Interact Type: %S\n", prompt, InteractType_ToString(roomEntity->Data.Interact.Type));
				}
				break;
			}

			if (roomEntityNode->Entity.Next == roomNode->Room.Entities)
			{
				break;
			}
			roomEntityNode = roomEntityNode->Entity.Next;
		}

		prompt = Str_Format(g_GameMemory.FrameArena, "%S\n", prompt);

		// Choose next room & skip the current from RoomList
		do
		{
			roomNode = firstIteration
				? worldModel->RoomList
				: roomNode->Room.Next;

			firstIteration = false;
		}
		while (roomNode == worldModel->CurrentRoom);
	}

#if 0
	// (Re)Planning
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "%S\n" "Replaning Reason: %S\n", prompt, STR("Initial Planning"));
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Task: %S\n", prompt, STR("None"));
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Failed Precondition: %S\n\n", prompt, STR("None"));
	}
#endif

	u64 allocatedAtEnd = g_GameMemory.FrameArena->Allocated;
	u64 delta = allocatedAtEnd - allocatedAtStart;
	u64 wasted = delta - prompt.Size;
	
	return prompt;

	/*
	Previous Recap: // LLM Generated
		Was going from Restroom back to the lab and noticed a dead body.
		Decided to hide in the break room.

	Self Info:
		Name: Scientist [1423]
		Position: (-1.5, 11.25)
		Held Prop: None [0] | CardboardBox [5134] 
		Status: Healthy | Wounded | Dead
		Mood: Scared | Angry | Sad | Mad

	World Model:
		Rooms:
			Lab [23]:
				Status: Current
				Connections:
					Hallway [17]: Open Door [19]
					Break Room [2]: Closed Door [20]
					Break Room [2]: Rat Door [15]

			Hallway [17]:
				Status: Previous
				Connections:
					Lab [23]: Open Door [19]
					Restroom [5]: Closed Door [1]
					Hallway [16]: Open Door [14]
				Entities:
					Coffee Machine [47]:
						Type: Interactable
						Interact Type: CoffeeMachine
					Door [19]:
						Type: Interactable
						Interact Type: Door
						Status: Closed
					Guard [22]:
						Type: Agent
						Status: Dead

			Break Room [2]:
				Status: Never visited
				Connections:
					Lab [23]: Closed Door [20]
					Lab [23]: Rat Door [15]

			Restroom [5]:
				Status: Recent
				Connections:
					Hallway [17]: Closed Door [1]
	
	Replanning Reason: Initial Planning / Plan Failure / Plan Success
	Task: None / Open Door
	Failed Precondition: None / Sufficient Access Level
	*/
}

LLMPlanner_ParsingResult LLMPlanner_ParseResponse(String response)
{
	LLMPlanner_ParsingResult result;

	result.Plan = (AIPlan*)Pool_Alloc(((LLMPlanner*)g_GameMemory.LLMPlanner)->PlanPool, sizeof(AIPlan));
	MemoryZero(result.Plan, sizeof(AIPlan));

	StringList responseLines = Str_Split(response, STR("\r\n"), g_GameMemory.FrameArena);

	// Parse Recap
	result.Recap = String{};
	{
		StringNode* recapLine = Str_List_PopFront(&responseLines);
		Assert(Str_BeginsWith(recapLine->String, STR("Recap: ")));

		result.Recap = Str_Skip(recapLine->String, STR("Recap: ").Size);
	}

	// TODO(yarik): Store Plan as String

	// Skip Till Action List Section
	{
		while (!Str_BeginsWith(responseLines.First->String, STR("Action List:")))
		{
			Str_List_PopFront(&responseLines);
		}

		// Pop "Action List:"
		Str_List_PopFront(&responseLines);
	}

#if 0
	// Parse Actions Count
	u64 actionsCount = 0;
	{
		String count = STR("0");

		String countLine = Str_List_PopFront(&responseLines)->String;

		//\tCount: 200\r\n
		u8* current = countLine.Data;
		u8* lineEnd = countLine.Data + countLine.Size;
		while (current < lineEnd)
		{
			u8* first = current;

			bool foundNumber = false;
			while (Char_IsDigit(*current, 10))
			{
				foundNumber = true;
				current++;
			}

			if (foundNumber)
			{
				count = Str_Range(first, current);
				break;
			}

			current++;
		}

		actionsCount = Str_ToU64(count);
	}
#endif

	// Parse Actions
	{
		while (responseLines.NodeCount > 0)
		{
			// Verify Action Formatting
			bool formattingIsCorrect = true;
			String actionString = Str_List_PopFront(&responseLines)->String;
			for (i32 i = 0; i < actionString.Size; i++)
			{
				u8 c = actionString.Data[i];

				if (Char_IsAlpha(c))
				{
					String expected = STR("Action:");
					String toCompare = Str(&actionString.Data[i], Min(actionString.Size - i, expected.Size));

					if (Str_Compare(Str(&actionString.Data[i], Min(actionString.Size - i, expected.Size)), expected) != 0)
					{
						formattingIsCorrect = false;
						SDL_LogError(
							SDL_LOG_CATEGORY_ERROR,
							"Invalid formatting of response Actions list.\n"
							"\tAction Index: %i.\n"
							"\tInvalid String: " STR_FMT,
							i, STR_ARG(toCompare));
					}

					break;
				}
			}

			if (!formattingIsCorrect)
			{
				continue;
			}

			AIAction* action = &result.Plan->Actions[result.Plan->ActionCount];
			*action = AIAction{};

			// Parse Type
			{
				String typeString = Str_List_PopFront(&responseLines)->String;
				StringList typeList = Str_Split(typeString, STR(": \r\n"), g_GameMemory.FrameArena);
				
				String typeName = typeList.Last->String;

				HashMap* typeNameToNum = HashMap_Create(g_GameMemory.FrameArena);
				HashMap_Add_Str_U64(typeNameToNum, STR("Idle"), AIActionType_Idle);
				HashMap_Add_Str_U64(typeNameToNum, STR("GoTo"), AIActionType_Move);
				HashMap_Add_Str_U64(typeNameToNum, STR("Interact"), AIActionType_Interact);
				HashMap_Add_Str_U64(typeNameToNum, STR("TakeProp"), AIActionType_TakeProp);
				HashMap_Add_Str_U64(typeNameToNum, STR("DropProp"), AIActionType_DropProp);

				action->Type = (AIActionType)HashMap_Get_Str_U64(typeNameToNum, typeName);
				if (action->Type == AIActionType_Invalid)
				{
					SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to find value for AIActionType: " STR_FMT, STR_ARG(typeName));
					//TODO(yarik): Dispose created AIAction
					//TODO(yarik): Decrement count?
					continue;
				}
			}

			// Parse Parameters
			switch (action->Type)
			{
				case AIActionType_Idle:
				{
					// Duration
					{
						String durationString = STR("0");
						String durationStringRaw = Str_List_PopFront(&responseLines)->String;

						u8* current = durationStringRaw.Data;
						u8* lineEnd = durationStringRaw.Data + durationStringRaw.Size;
						while (current < lineEnd)
						{
							u8* first = current;

							bool foundNumber = false;
							while (Char_IsDigit(*current, 10) || *current == '.')
							{
								foundNumber = true;
								current++;
							}

							if (foundNumber)
							{
								durationString = Str_Range(first, current);
								break;
							}

							current++;
						}

						action->Idle.Duration = Str_ToF32(durationString);
					}
				}
				break;

				case AIActionType_Move:
				{
					// Target Position
					{
#if 0
						u32 index = 0;
						f32 targetPosition[2] = {};
						String targetPositionRaw = Str_List_PopFront(&responseLines)->String;

						StringList targetPositionList = Str_Split(targetPositionRaw, STR("( ,)"), g_GameMemory.FrameArena);
						while (targetPositionList.NodeCount > 0)
						{
							String coordinate = Str_List_PopFront(&targetPositionList)->String;

							if (coordinate.Size > 0 && (Char_IsDigit(coordinate.Data[0], 10) || coordinate.Data[0] == '-'))
							{
								targetPosition[index++] = Str_ToF32(coordinate);
							}
						}

						action->Move.TargetPosition = glm::vec3(targetPosition[0], 0.0f, targetPosition[1]);
#endif

						EntityHandle target = ENTITY_NIL_HANDLE;
						String targetRaw = Str_List_PopFront(&responseLines)->String;

						StringList targetSplit = Str_Split(targetRaw, STR("[]"), g_GameMemory.FrameArena);
						while (targetSplit.NodeCount > 0)
						{
							String targetString = Str_List_PopFront(&targetSplit)->String;

							if (targetString.Size > 0 && Char_IsDigit(targetString.Data[0], 10))
							{
								target = Str_ToU64(targetString);
							}
						}

						Entity* entity = Entity_Get(target);
						action->Move.TargetPosition = glm::vec3(entity->WorldTRS[3].x, 0, entity->WorldTRS[3].z);
					}
				}
				break;

				case AIActionType_Interact:
				{
					// Target
					{
						EntityHandle target = ENTITY_NIL_HANDLE;
						String targetRaw = Str_List_PopFront(&responseLines)->String;

						StringList targetSplit  = Str_Split(targetRaw, STR("[]"), g_GameMemory.FrameArena);
						while (targetSplit.NodeCount > 0)
						{
							String targetString = Str_List_PopFront(&targetSplit)->String;

							if (targetString.Size > 0 && Char_IsDigit(targetString.Data[0], 10))
							{
								target = Str_ToU64(targetString);
							}
						}

						action->Interact.Target = target;
					}
					
					Entity* targetInteract = Entity_Get(action->Interact.Target);
					Entity* door = Entity_Get(targetInteract->Data.Interact.ParamsStatic[0].Entity);
					action->Interact.Params[0].Bool = !door->Data.Door.IsOpen;
				}
				break;

				case AIActionType_TakeProp:
				{
					// Prop
					{
						EntityHandle prop = ENTITY_NIL_HANDLE;
						String propRaw = Str_List_PopFront(&responseLines)->String;

						StringList propSplit  = Str_Split(propRaw, STR("[]"), g_GameMemory.FrameArena);
						while (propSplit.NodeCount > 0)
						{
							String propString = Str_List_PopFront(&propSplit)->String;

							if (propString.Size > 0 && Char_IsDigit(propString.Data[0], 10))
							{
								prop = Str_ToU64(propString);
							}
						}

						action->TakeProp.Prop = prop;
					}
				}
				break;

				case AIActionType_DropProp:
					break;
			}

			if (action->Type == AIActionType_TakeProp || action->Type == AIActionType_Interact)
			{
				result.Plan->Actions[result.Plan->ActionCount+1] = result.Plan->Actions[result.Plan->ActionCount];

				EntityHandle targetHandle = action->Type == AIActionType_Interact
					? action->Interact.Target
					: action->TakeProp.Prop;
				Entity* target = Entity_Get(targetHandle);

				// move (copy) the action parsed above to the next slot 
				result.Plan->Actions[result.Plan->ActionCount + 1] = result.Plan->Actions[result.Plan->ActionCount];

				action->Type = AIActionType_Move;
				action->Move.TargetPosition = glm::vec3(target->WorldTRS[3].x, 0, target->WorldTRS[3].z);

				result.Plan->ActionCount++;
			}

			result.Plan->ActionCount++;
		}
	}

	return result;

	/*
	---------- LLM Response Example ----------
	NOTE(yarik): Tabs are purely visual
	------------------------------------------

	Recap: Saw Player at (-1.5, 12.0) at 4.44.

	Plan: The goal is to find player...

	Action List:
		Action:
			Type: Idle
			Duration: 1.5
		Action:
			Type: Move
			TargetPosition: (0.5, 3.25)
		Action:
			Type: Interact
			Target: [4123]
			Params: ?????
		Action:
			Type: TakeProp
			Prop: [1342]
		Action:
			Type: DropProp

	------------------------------------------
	*/
}

AIAction* LLMPlanner_CollectAvailableActions(EntityHandle entityHandle, Arena* arena, u32* outActionCount)
{
	AIAction* actions = ALLOC(arena, AIAction, 128);

	Entity* entity = Entity_Get(entityHandle);

#define ADD_ACTION(action) actions[(*outActionCount)++] = action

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


void LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction, String failureReason)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	Entity* agent = Entity_Get(entityHandle);
	Assert(HAS_FLAGS(agent->Components, EntityComponent_AI));

	LLMConversation* conversation = LLM_Conversation_Create(false);
	{
		LLM_Conversation_AppendStage(conversation, Str_FromCStr(g_RawSystemPrompt), LLMRole_System, LLMStageFlags_DecodeOnly);

		String promptRaw = LLMPlanner_PreparePrompt(entityHandle, failedAction, failureReason);
		LLM_Conversation_AppendStage(conversation, promptRaw, LLMRole_User, LLMStageFlags_Thinking);

		LLM_Conversation_AppendStage(conversation, Str_FromCStr(g_RawFormalizationPrompt), LLMRole_User, LLMStageFlags_Grammar);
	}

	conversation->Next = (LLMConversation*)agent->AI.History;
	agent->AI.History = conversation;
	
	LLM_SubmitConversation(conversation);
}


bool LLMPlanner_DevisePlanFor_Hardcoded(EntityHandle entityHandle)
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

static AI_PlayActionResult AI_PlayAction(AIAction* action, AIPlan* plan, Entity* entity, String* failureReason)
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
				*failureReason = STR("Invalid interact target handle.");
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
						*failureReason = STR("Invalid interact door handle.");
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
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to take NIL prop", STR_ARG(entity->Name), entity->Handle);
				
				*failureReason = STR("Invalid prop handle.");
				return AI_PlayActionResult_Failure;
			}
			else if (entity->HeldProp != ENTITY_NIL_HANDLE)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to take " STR_FMT " [%u] prop while already holding the prop " STR_FMT " [%u]",
					STR_ARG(entity->Name), entity->Handle, STR_ARG(Entity_Get(entity->HeldProp)->Name), entity->HeldProp, STR_ARG(prop->Name), prop->Handle);
				
				Entity* heldProp = Entity_Get(entity->HeldProp);
				*failureReason = Str_Format(g_GameMemory.FrameArena, "Already holding a prop %S [%u].", heldProp->Name, heldProp->Handle);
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
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Entity " STR_FMT " [%u] tried to drop prop while holding nothing.", STR_ARG(entity->Name), entity->Handle);
				
				*failureReason = STR("Entity doesn't hold any prop.");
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

	*failureReason = STR("Something went wrong.");
	return AI_PlayActionResult_Failure;
}

AI_TickPlanResult AI_TickPlan(EntityHandle entityHandle, String* failureReason)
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

	AI_PlayActionResult result = AI_PlayAction(currentAction, plan, entity, failureReason);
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
		case AIActionType_Interact:
			result = STR("Interact");
			break;
		case AIActionType_TakeProp:
			result = STR("TakeProp");
			break;
		case AIActionType_DropProp:
			result = STR("DropProp");
			break;
		default:
			result = STR("INVALID");
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Tried to get name of an invalid AIActionType: %u", type);
			break;
	}

	return result;
}