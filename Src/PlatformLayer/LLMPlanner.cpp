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

const String g_RawStrategyPrompt = STR(
	"You are an NPC in a 2d top down action game. You will be given the state of the world as seen by you. Entity IDs are given in square braces [].\n\n"

	"The World consists of a several named Rooms.\n"
	"Each Room contains arbitrary amount of Entities.\n"
	"Entities could be of such types:\n"
	"- Agent - another living NPC, just like you;\n"
	"- Interact - Agents could perform some interactions with Entities of this type(e.g.Open / Close door);\n"
	"- Prop - Entity which represents some item(e.g.CardboardBox). Props could be picked up and dropped down by the Agent Entities;\n"
	"Each entity could only be present in ONE of the rooms at a time.\n"

	"You would be provided with information about yourself, which includes:\n"
	"- Name - your name, which also includes your handle(identifier);\n"
	"- Holding Prop - Entity of type Prop, which you've picked up and currently holding in hands;\n"
	"You can ONLY hold ONE Prop at a time. You are already holding a Prop and want to pick up another, then you should firstly drop held prop, and ONLY than you are allowed to pick up another one.\n\n"

	"Agents could hold and walk with Prop Entity, ONLY after they picked it up.\n\n"

	"Rooms have connections between them, which are defined by the Entities of type Interact with Door parameter;\n"
	"When you interact with an Door Interact Entity, you either open the door or close it.\n"
	"Opening or closing a door doesn't teleports you to the opposite room, it just unblocks a path to it.\n\n"

	"The NPC is able to: move towards some entity, pickup or drop a prop, open or close a door.\n"
	"Do not perform any actions yet, formulate a strategy.\n"
	"Output a set of steps (NOT concrete actions) that should be taken (one or multiple times) to achieve the goal.\n"
	"Do not rush, take your time to think about strategy properly.\n"
);

const String g_RawSystemPrompt = STR(
	"You are an NPC in a 2d top down action game. You will be given the state of the world as seen by you. Entity IDs are given in square braces []. Never refer to entities that weren't mentioned before.\n\n"

	"The World consists of a several named Rooms.\n"
	"Each Room contains arbitrary amount of Entities.\n"
	"Entities could be of such types:\n"
	"- Agent - another living NPC, just like you;\n"
	"- Interact - Agents could perform some interactions with Entities of this type(e.g.Open / Close door);\n"
	"- Prop - Entity which represents some item(e.g.CardboardBox). Props could be picked up and dropped down by the Agent Entities;\n"
	"Each entity could only be present in ONE of the rooms at a time.\n"

	"You would be provided with information about yourself, which includes:\n"
	"- Name - your name, which also includes your handle(identifier);\n"
	"- Holding Prop - Entity of type Prop, which you've picked up and currently holding in hands;\n"
	"You can ONLY hold ONE Prop at a time. You are already holding a Prop and want to pick up another, then you should firstly drop held prop, and ONLY than you are allowed to pick up another one.\n\n"

	"Agents could hold and walk with Prop Entity, ONLY after they picked it up.\n\n"

	"Rooms have connections between them, which are defined by the Entities of type Interact with Door parameter;\n"
	"Opening or closing a door doesn't teleports you to the opposite room, it just unblocks a path to it.\n"
	"To actually move to a room, you have to use the goto action on that room.\n\n"

	"Given a strategy, produce a list of executable actions (from 1 up to 10).\n"
	"You don't have to achieve the goal within the given number of actions, these are just the next steps. You will later be allowed to continue from where you left off.\n"
	"Before adding an action to the list, ask yourself if all preconditions are fulfilled. If no, pick an action to fulfill them and repeat the question.\n"
	"You are not allowed to use actions whose preconditions aren't fulfilled!\n\n"

	"Available actions, their preconditions:\n"
	"- GoTo (entityID target_entity). Preconditions: the target entity has to be reachable without going through closed doors.\n"
	//"- Idle (float duration_seconds). Preconditions: none.\n"
	"- OpenDoor (entityID door). Preconditions: you are standing near the door entity.\n"
	"- CloseDoor (entityID door). Preconditions: you are standing near the door entity.\n"
	"- TakeProp (entityID prop). Preconditions: you aren't already holding a prop.\n"
	"- DropProp. Preconditions: you are holding a prop."

	//"Additional rules:\n"
	//"Important: Pay attention to your current room, which is stated in the world model section as first of the rooms!\n"
	//"In order to move a prop, you should take the prop, go to the desired location and then drop the prop. You can only move one prop at a time."
);

String g_RawFormalizationPrompt = STR(
	"Now formalize the final list of actions one by one. You don't have to come up with actions to fill up the list.\n"
	"Important: DO NOT skip first action in the list. Start from it and move one by one. Process only actions in the list!"
	
	//"After the list of actions, shortly (in just a couple of sentences) access the progress.\n"
	//"Describe what stage of the strategy will you be at after the current plan is completed.\n"
	//"Do NOT describe concrete actions, but rather how much of the goal will have been completed."
);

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
				roomNode = (ModelNode*)Pool_Alloc(planner->ModelNodePool, sizeof(ModelNode));
				*roomNode = ModelNode{};
				roomNode->Room.Handle = oppositeRoom->Handle;
				roomNode->Room.Visited = false;

				roomNode->Room.Next = worldModel->RoomList;
				worldModel->RoomList = roomNode;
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
				roomNode = (ModelNode*)Pool_Alloc(planner->ModelNodePool, sizeof(ModelNode));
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

String LLMPlanner_SerializeWorldModel(EntityHandle entityHandle)
{
	Entity* entity = Entity_Get(entityHandle);
	WorldModel* worldModel = &entity->AI.WorldModel;

	String outStr{};

	// Self Info
	{
		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "Information about yourself:\n", outStr);
		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "- Name: %S [%u]\n", outStr, entity->Name, entity->Handle);

		Entity* currentRoom = Entity_Get(worldModel->CurrentRoom->Room.Handle);
		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "- Current Room: %S [%u]\n", outStr, currentRoom->Name, currentRoom->Handle);

		Entity* heldProp = Entity_Get(entity->HeldProp);
		String heldPropName = heldProp->Handle == ENTITY_NIL_HANDLE ? STR("None") : heldProp->Name;
		u32 heldPropHandle = heldProp->Handle == ENTITY_NIL_HANDLE ? 0 : heldProp->Handle;
		String heldPropComment = heldProp->Handle == ENTITY_NIL_HANDLE
			? STR("Currently not holding any prop!")
			: STR("Already holding the prop!");
		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "- Held Prop: %S [%u] (%S)\n", outStr, heldPropName, heldPropHandle, heldPropComment);
	}

	// World Model
	outStr = Str_Format(g_GameMemory.FrameArena, "%S\n" "Current information about the World:", outStr);

	// Start with Current Room, so it will always be first in the list
	bool firstIteration = true;
	ModelNode* roomNode = worldModel->CurrentRoom;
	while (roomNode != nullptr)
	{
		Entity* room = Entity_Get(roomNode->Room.Handle);

		outStr = Str_Format(g_GameMemory.FrameArena, "%S\n" "Room %S [%u]:\n", outStr, room->Name, room->Handle);

		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\t%S\n", outStr, roomNode->Room.Visited ? STR("Visited") : STR("Not Visited"));

		if (roomNode->Room.Visited)
		{
			ModelNode* roomEntityNode = roomNode->Room.Entities;
			if (roomEntityNode == nullptr)
			{
				outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\tThere are no entities in the %S.\n", outStr, room->Name);
			}
			else
			{
				outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\tEntities in the %S:\n", outStr, room->Name);

				while (roomEntityNode != nullptr)
				{
					Entity* roomEntity = Entity_Get(roomEntityNode->Entity.Handle);

					if (roomEntity->Handle != entity->HeldProp
						&& !(roomEntity->Type == EntityType_Interact && roomEntity->Data.Interact.Type == InteractType_Door))
					{
						outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\t- %S: %S [%u]\n", outStr, EntityType_ToString(roomEntity->Type), roomEntity->Name, roomEntity->Handle);
					}

					if (roomEntityNode->Entity.Next == roomNode->Room.Entities)
					{
						break;
					}
					roomEntityNode = roomEntityNode->Entity.Next;
				}
			}
		}

		// Choose next room & skip the current from RoomList
		do
		{
			roomNode = firstIteration
				? worldModel->RoomList
				: roomNode->Room.Next;

			firstIteration = false;
		} while (roomNode == worldModel->CurrentRoom);
	}

	outStr = Str_Format(g_GameMemory.FrameArena, "%S\n" "Connections between rooms:\n", outStr);
	roomNode = worldModel->RoomList;
	while (roomNode != nullptr)
	{
		Entity* room = Entity_Get(roomNode->Room.Handle);

		for (i32 i = 0; i < room->Data.Room.DoorsCount; i++)
		{
			Entity* door = Entity_Get(room->Data.Room.Doors[i]);

			Assert((room->Handle == door->Data.Door.RoomA || room->Handle == door->Data.Door.RoomB) && "Sanity Check");
			Entity* oppositeRoom = Entity_Get(room->Handle == door->Data.Door.RoomA ? door->Data.Door.RoomB : door->Data.Door.RoomA);

			// Check whether door already has been processed
			bool doorProcessed = false;
			ModelNode* checkOppositeRoom = worldModel->RoomList;
			while (checkOppositeRoom != roomNode)
			{
				if (checkOppositeRoom->Room.Handle == oppositeRoom->Handle)
				{
					doorProcessed = true;
					break;
				}

				checkOppositeRoom = checkOppositeRoom->Room.Next;
			}

			if (!doorProcessed)
			{
				String doorType = door->Data.Door.Type == DoorType_Default ? STR("Door") : STR("Rat Door");
				String doorStatus = door->Data.Door.IsOpen ? STR("Open") : STR("Closed");
				outStr = Str_Format(g_GameMemory.FrameArena,
					"%S"
					"- %S [%u] and %S [%u] via %S %S [%u]\n",
					outStr,
					room->Name, room->Handle, oppositeRoom->Name, oppositeRoom->Handle, doorStatus, doorType, door->Data.Door.InteractHandle);
			}
		}

		// Choose next room & skip the current from RoomList
		roomNode = roomNode->Room.Next;
	}

	return outStr;
}

String LLMPlanner_PreparePlanPrompt(EntityHandle entityHandle, String strategy, AIAction* failedAction, String failureReason)
{
	u64 allocatedAtStart = g_GameMemory.FrameArena->Allocated;

	String prompt = String{};

	// Failed Action Description
	if (failedAction != nullptr)
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "Failed to execute previous plan.\n", prompt, AIActionType_ToString(failedAction->Type));
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Failed Action: %S\n", prompt, AIActionType_ToString(failedAction->Type));
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Reason of failure: %S\n\n", prompt, failureReason);
	}

	//prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Strategy:\n" "%S\n\n", prompt, strategy);

	//prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Progress so far:\n" "%S\n\n", prompt, Entity_Get(entityHandle)->AI.Progress);

	prompt = Str_Format(g_GameMemory.FrameArena, "%S" "%S", prompt, LLMPlanner_SerializeWorldModel(entityHandle));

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

String LLMPlanner_PrepareStrategyPrompt(EntityHandle entityHandle, String goal)
{
	String outStr{};

	outStr = Str_Format(g_GameMemory.FrameArena, "%S\nGoal: %S", 
		g_RawStrategyPrompt,
		goal);

	return outStr;
}

LLMPlanner_ParsingResult LLMPlanner_ParseResponse(String response)
{
	LLMPlanner_ParsingResult result;

	result.Plan = (AIPlan*)Pool_Alloc(((LLMPlanner*)g_GameMemory.LLMPlanner)->PlanPool, sizeof(AIPlan));
	MemoryZero(result.Plan, sizeof(AIPlan));

	HashMap* typeNameToNum = HashMap_Create(g_GameMemory.FrameArena);
	HashMap_Add_Str_U64(typeNameToNum, STR("Idle"), AIActionType_Idle);
	HashMap_Add_Str_U64(typeNameToNum, STR("GoTo"), AIActionType_Move);
	HashMap_Add_Str_U64(typeNameToNum, STR("OpenDoor"), AIActionType_Interact);
	HashMap_Add_Str_U64(typeNameToNum, STR("CloseDoor"), AIActionType_Interact);
	HashMap_Add_Str_U64(typeNameToNum, STR("TakeProp"), AIActionType_TakeProp);
	HashMap_Add_Str_U64(typeNameToNum, STR("DropProp"), AIActionType_DropProp);

	StringList responseLines = Str_Split(response, STR("\n"), g_GameMemory.FrameArena);

	// Parse Actions
	{
		//while (!Str_BeginsWith(responseLines.First->String, STR("Progress:")))
		while (responseLines.NodeCount > 0)
		{
			String actionString = Str_List_PopFront(&responseLines)->String;
			StringList actionParts = Str_Split(actionString, STR(" []"), g_GameMemory.FrameArena);

			AIAction* action = &result.Plan->Actions[result.Plan->ActionCount];
			*action = AIAction{};

			// Parse Type
			String typeName = Str_List_PopFront(&actionParts)->String;
			{
				action->Type = (AIActionType)HashMap_Get_Str_U64(typeNameToNum, typeName);
				if (action->Type == AIActionType_Invalid)
				{
					SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to find value for AIActionType: " STR_FMT, STR_ARG(typeName));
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
						f32 duration = 0.0f;
						String durationString = Str_List_PopFront(&actionParts)->String;
						if (durationString.Size > 0 && Char_IsDigit(durationString.Data[0], 10))
						{
							duration = Str_ToF32(durationString);
						}

						action->Idle.Duration = duration;
					}
				}
				break;

				case AIActionType_Move:
				{
					// Target Position
					{
						EntityHandle target = ENTITY_NIL_HANDLE;
						String targetString = Str_List_PopFront(&actionParts)->String;
						if (targetString.Size > 0 && Char_IsDigit(targetString.Data[0], 10))
						{
							target = Str_ToU64(targetString);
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
						String targetString = Str_List_PopFront(&actionParts)->String;
						if (targetString.Size > 0 && Char_IsDigit(targetString.Data[0], 10))
						{
							target = Str_ToU64(targetString);
						}

						action->Interact.Target = target;
					}
					
					Entity* targetInteract = Entity_Get(action->Interact.Target);
					Entity* door = Entity_Get(targetInteract->Data.Interact.ParamsStatic[0].Entity);

					// Door Params
					{
						HashMap* typeNameToParam = HashMap_Create(g_GameMemory.FrameArena);
						HashMap_Add_Str_U64(typeNameToParam, STR("OpenDoor"), 1);
						HashMap_Add_Str_U64(typeNameToParam, STR("CloseDoor"), 0);

						action->Interact.Params[0].Bool = HashMap_Get_Str_U64(typeNameToParam, typeName);;
					}
				}
				break;

				case AIActionType_TakeProp:
				{
					// Prop
					{
						EntityHandle prop = ENTITY_NIL_HANDLE;
						String propString = Str_List_PopFront(&actionParts)->String;
						if (propString.Size > 0 && Char_IsDigit(propString.Data[0], 10))
						{
							prop = Str_ToU64(propString);
						}

						action->TakeProp.Prop = prop;
					}
				}
				break;

				case AIActionType_DropProp:
					break;
			}

			if (action->Type == AIActionType_Interact || action->Type == AIActionType_TakeProp)
			{
				// move (copy) the action parsed above to the next slot 
				result.Plan->Actions[result.Plan->ActionCount+1] = result.Plan->Actions[result.Plan->ActionCount];

				EntityHandle targetHandle = action->Type == AIActionType_Interact
					? action->Interact.Target
					: action->TakeProp.Prop;
				Entity* target = Entity_Get(targetHandle);

				action->Type = AIActionType_Move;
				action->Move.TargetPosition = glm::vec3(target->WorldTRS[3].x, 0, target->WorldTRS[3].z);

				result.Plan->ActionCount++;
			}

			result.Plan->ActionCount++;
		}
	}

#if 0
	// Parse Plan Summary
	result.Progress = String{};
	{
		StringNode* summaryLine = Str_List_PopFront(&responseLines);
		Assert(Str_BeginsWith(summaryLine->String, STR("Progress: ")));

		result.Progress = Str_Skip(summaryLine->String, STR("Progress: ").Size);
		if (Str_EndsWith(result.Progress, STR("<eos>")))
		{
			result.Progress.Size -= STR("<eos>").Size;
		}
	}
#endif

	return result;

	/*
	---------- LLM Response Example ----------
	NOTE(yarik): Tabs are purely visual
	------------------------------------------

	Actions:
		Idle 1.5
		GoTo [24187148]
		Interact [4123] Open/Close
		TakeProp [1342]
		DropProp

	Plan Summary: The goal is to find player...

	------------------------------------------
	*/
}

void* LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction, String failureReason)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	Entity* agent = Entity_Get(entityHandle);
	Assert(HAS_FLAGS(agent->Components, EntityComponent_AI));

	LLMConversation* conversation = LLM_Conversation_Create(true, false);
	{
		LLM_Conversation_AppendStage(conversation, STR("Decoding Prompt"), g_RawSystemPrompt, LLMRole_System, LLMStageFlags_DecodeOnly);

		String promptRaw = LLMPlanner_PreparePlanPrompt(entityHandle, agent->AI.Strategy, failedAction, failureReason);
		LLM_Conversation_AppendStage(conversation, STR("Planning"), promptRaw, LLMRole_User, LLMStageFlags_DisableThinkingPF);

		LLM_Conversation_AppendStage(conversation, STR("Formalizing"), g_RawFormalizationPrompt, LLMRole_User, LLMStageFlags_Grammar);
	}

	conversation->Next = (LLMConversation*)agent->AI.History;
	agent->AI.History = conversation;
	
	LLM_SubmitConversation(conversation);

	return conversation;
}

void* LLMPlanner_StartDevisingStrategyFor(EntityHandle entityHandle, String goal)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	Entity* agent = Entity_Get(entityHandle);
	Assert(HAS_FLAGS(agent->Components, EntityComponent_AI));

	LLMConversation* conversation = LLM_Conversation_Create(true, false);
	{
		String systemRaw = LLMPlanner_PrepareStrategyPrompt(entityHandle, goal);
		LLM_Conversation_AppendStage(conversation, STR("Decoding Prompt"), systemRaw, LLMRole_System, LLMStageFlags_DecodeOnly);

		String worldStatePrompt = LLMPlanner_SerializeWorldModel(entityHandle);
		LLM_Conversation_AppendStage(conversation, STR("Devising Strategy"), worldStatePrompt, LLMRole_User, LLMStageFlags_None);
	}

	conversation->Next = (LLMConversation*)agent->AI.History;
	agent->AI.History = conversation;

	LLM_SubmitConversation(conversation);

	return conversation;
}


bool LLMPlanner_DevisePlanFor_Hardcoded(EntityHandle entityHandle)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	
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

			if(prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to take entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(entity->Name), entity->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(prop->Type)));

				*failureReason = Str_Format(g_GameMemory.FrameArena, "Can't take entity of type %S! Only entities of Prop type are allowed to be picked up!", EntityType_ToString(prop->Type));
				return AI_PlayActionResult_Failure;
			}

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
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to drop prop while holding nothing.",
					STR_ARG(entity->Name), entity->Handle);
				
				*failureReason = STR("Entity doesn't hold any prop.");
				return AI_PlayActionResult_Failure;
			}
			
			if (prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Dropped entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(entity->Type)));
			}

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
	if (entity->AI.Strategy.Size < 1) return AI_TickPlanResult_NoStrategy;

	AIPlan* plan = entity->AI.Plan;
	if (plan == nullptr) return AI_TickPlanResult_NoPlan;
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