#include "LLMPlanner.h"
#include "LLM.h"
#include "DecisionModel.h"
#include "Entity.h"
#include "Physics.h"
#include "Rendering.h"
#include "Navigation.h"
#include "Serialization.h"

#include <SDL3/SDL.h>

//"First of all, check previous recap and actual world model. Understand what have changed since last planning.\n"
//"Produce a short text recap of what has happened so far, what changed and what's current status.\n"

const String g_StrategyPrompt = STR(
	"Do not perform any actions yet, formulate a strategy.\n"
	"Output a set of steps (NOT concrete actions) that should be taken (one or multiple times) to achieve the goal.\n"
	"Do not rush, take your time to think about strategy properly.\n"
);

const String g_PlanningSystemPromptCommon = STR(
	"You are an NPC in a 2d top down action game.\n\n"

	"The World consists of a several named Rooms.\n"
	"Rooms have connections between them (Doors). You can use those to find your way from one room to another.\n\n"

	"Each Room contains arbitrary amount of Entities.\n"
	"Entity IDs are given in square braces []. Never refer to entities that weren't mentioned before.\n"
	"Entities could be of such types:\n"
	"- Agent - another living NPC, just like you;\n"
	"- Interact - Agents could perform some interactions with Entities of this type(e.g. Open/Close door, Turn on/off lights etc.);\n"
	"- Prop - Entity which represents some item(e.g. CardboardBox). Props can be picked up and dropped by the Agent Entities (like you);\n"
	"Each entity could only be present in ONE of the rooms at a time.\n\n"

	"You act by using the following actions (pay attention to their preconditions!):\n"
	"- GoTo (entityID target_entity). Preconditions: the target entity has to be reachable without going through closed doors.\n"
	//"- Idle (float duration_seconds). Preconditions: none.\n"
	"- OpenDoor (entityID door). Preconditions: you are standing near the door entity.\n"
	"- CloseDoor (entityID door). Preconditions: you are standing near the door entity.\n"
	"- TurnOnLights (entityID lightSwitch). Preconditions: you are standing near the lights switch entity.\n"
	"- TurnOffLights (entityID lightSwitch). Preconditions: you are standing near the lights switch entity.\n"
	"- TakeProp (entityID prop). Preconditions: you aren't already holding a prop. Effects: the prop is in your hands, you can't pick up anything else.\n"
	"- DropProp. Preconditions: you are holding a prop.\n\n"

	"You can walk while holding a prop (after picking it up), that is how you move them.\n\n"

	"Some rules you MUST follow:\n"
	"- You can hold ONLY ONE Prop at a time, it occupies your hands. If you are already holding a Prop and want to pick up another, then you should firstly drop the prop you are holding, and ONLY than you are allowed to pick up another one.\n"
	"- You CAN'T play two TakeProp actions in a row!\n"
	"- Opening or closing a door doesn't teleports you to the opposite room, it just unblocks a path to it. To actually move into a room, you have to use the goto action on that room, after you've opened a door to that room with the OpenDoor action.\n\n"

	//"Additional rules:\n"
	//"Important: Pay attention to your current room, which is stated in the world model section as first of the rooms!\n"
	//"In order to move a prop, you should take the prop, go to the desired location and then drop the prop. You can only move one prop at a time."
);

const String g_PlanningStrategySystemPrompt = STR(
	"Given a strategy, produce a list of executable actions (from 1 up to 10).\n"
	"You don't have to achieve the goal within the given number of actions, these are just the next steps. You will later be allowed to continue from where you left off.\n"
	"Before adding an action to the list, ask yourself if all preconditions are fulfilled. If no, pick an action to fulfill them and repeat the question.\n"
	"You are not allowed to use actions whose preconditions aren't fulfilled!\n\n"
);

const String g_PlanningSimpleSystemPrompt = STR(
	"Given a goal, produce a list of executable actions (from 1 up to 10).\n"
	"You don't have to achieve the goal within the given number of actions, these are just the next steps. You will later be allowed to continue from where you left off.\n"
	"Before adding an action to the list, ask yourself if all preconditions are fulfilled. If no, pick an action to fulfill them and repeat the question.\n"
	"You are not allowed to use actions whose preconditions aren't fulfilled!\n\n"
);

String g_FormalizationPrompt = STR(
	"Formalize the list of actions one by one. You don't have to come up with actions to fill up the list.\n"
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
		sizeof(ModelNode), 25);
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

					Pool_Free(planner->ModelNodePool, modelEntity);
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
					ModelNode* newEntityModel = (ModelNode*)Pool_Alloc(planner->ModelNodePool, sizeof(ModelNode));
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

									Pool_Free(planner->ModelNodePool, entityNode);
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

		// Print Room Lights
		ModelNode* lightSwitchNode = roomNode->Room.Entities.First;
		while (lightSwitchNode != nullptr)
		{
			Entity* lightSwitch = Entity_Get(lightSwitchNode->Entity.Handle);
			
			if (lightSwitch->Type == EntityType_Interact && lightSwitch->Data.Interact.Type == InteractType_LightSwitch)
			{
				// TODO(yarik): Currently, it always knows the current state of lights. Change to know only observed state?
				bool lightsEnabled = false;
				for (i32 i = 0; i < INTERACT_PARAM_COUNT; i++)
				{
					Entity* light = Entity_Get(lightSwitch->Data.Interact.ParamsStatic[i].Entity);
					if (light->Handle != ENTITY_NIL_HANDLE)
					{
						lightsEnabled = light->Enabled;
						break;
					}
				}

				outStr = lightsEnabled
					? Str_Format(g_GameMemory.FrameArena, "%S" "\tLights are on.\n", outStr)
					: Str_Format(g_GameMemory.FrameArena, "%S" "\tLights are off.\n", outStr);
			}

			lightSwitchNode = lightSwitchNode->Entity.Next;
		}

		// Print Room Entities
		if (roomNode->Room.Visited)
		{
			ModelNode* roomEntityNode = roomNode->Room.Entities.First;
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
						outStr = roomEntity->Type == EntityType_Interact
							? Str_Format(g_GameMemory.FrameArena, "%S" "\t- %S: %S [%u]\n", outStr, InteractType_ToString(roomEntity->Data.Interact.Type), roomEntity->Name, roomEntity->Handle)
							: Str_Format(g_GameMemory.FrameArena, "%S" "\t- %S: %S [%u]\n", outStr, EntityType_ToString(roomEntity->Type), roomEntity->Name, roomEntity->Handle);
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

String LLMPlanner_PreparePlanPrompt(EntityHandle entityHandle, String strategy, bool finishedPlan, AIAction* failedAction, String failureReason)
{
	u64 allocatedAtStart = g_GameMemory.FrameArena->Allocated;

	String prompt = String{};

	if (finishedPlan)
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "Successfuly completed previous plan!\n\n");
	}

	// Failed Action Description
	else if (failedAction != nullptr)
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "Failed to execute previous plan!\n");
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Failed Action: %S\n", prompt, AIActionType_ToString(failedAction->Type));
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Reason of failure: %S\n\n", prompt, failureReason);
	}

	if (strategy.Size > 0)
	{
		prompt = Str_Format(g_GameMemory.FrameArena, "%S" "Strategy:\n" "%S\n\n", prompt, strategy);
	}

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
		g_StrategyPrompt,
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
	HashMap_Add_Str_U64(typeNameToNum, STR("TurnOnLights"), AIActionType_Interact);
	HashMap_Add_Str_U64(typeNameToNum, STR("TurnOffLights"), AIActionType_Interact);
	HashMap_Add_Str_U64(typeNameToNum, STR("TakeProp"), AIActionType_TakeProp);
	HashMap_Add_Str_U64(typeNameToNum, STR("DropProp"), AIActionType_DropProp);

	StringList responseLines = Str_Split(response, STR("\n"), g_GameMemory.FrameArena);

	// Parse Actions
	{
		//while (!Str_BeginsWith(responseLines.First->String, STR("Progress:")))
		while (responseLines.NodeCount > 0 && result.Plan->ActionCount < AI_PLAN_MAX_ACTION_COUNT)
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
						EntityHandle targetHandle = ENTITY_NIL_HANDLE;
						String targetString = Str_List_PopFront(&actionParts)->String;
						if (targetString.Size > 0 && Char_IsDigit(targetString.Data[0], 10))
						{
							targetHandle = Str_ToU64(targetString);
						}

						Entity* target = Entity_Get(targetHandle);
						action->Move.Target = target->Handle;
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

					// Set Up Dynamic Params
					switch (targetInteract->Data.Interact.Type)
					{
						case InteractType_Door:
						{
							Entity* door = Entity_Get(targetInteract->Data.Interact.ParamsStatic[0].Entity);

							HashMap* typeNameToParam = HashMap_Create(g_GameMemory.FrameArena);
							HashMap_Add_Str_U64(typeNameToParam, STR("OpenDoor"), 1);
							HashMap_Add_Str_U64(typeNameToParam, STR("CloseDoor"), 0);

							action->Interact.Params[0].Bool = HashMap_Get_Str_U64(typeNameToParam, typeName);
						}
						break;

						case InteractType_LightSwitch:
						{
							HashMap* typeNameToParam = HashMap_Create(g_GameMemory.FrameArena);
							HashMap_Add_Str_U64(typeNameToParam, STR("TurnOnLights"), 1);
							HashMap_Add_Str_U64(typeNameToParam, STR("TurnOffLights"), 0);

							action->Interact.Params[0].Bool = HashMap_Get_Str_U64(typeNameToParam, typeName);
						}
						break;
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
				action->Move.Target = target->Handle;
				
				result.Plan->ActionCount++;
			}

			result.Plan->ActionCount++;
		}
	}

	Assert(result.Plan->ActionCount > 0);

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

struct AIActionNode
{
	AIAction Action;
	AIActionNode* Next;
};

struct AIActionList
{
	AIActionNode* First;
	AIActionNode* Last;
	u32 Count;
};

AIActionList LLMPlanner_GetAvailableActions(EntityHandle agentHandle)
{
	Entity* agent = Entity_Get(agentHandle);

	AIActionList list = {};
#define ADD_NODE_TO_LIST() SLLQueuePush(list.First, list.Last, node); list.Count++

	if (agent->HeldProp != ENTITY_NIL_HANDLE)
	{
		AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
		node->Action.Type = AIActionType_DropProp;

		ADD_NODE_TO_LIST();
	}

	// ADGADLGKAD:LGK:ADGKD:ALG
	ModelNode* roomNode = agent->AI.WorldModel.CurrentRoom;
	{
		Entity* currentRoom = Entity_Get(roomNode->Room.Handle);

		for (i32 i = 0; i < currentRoom->Data.Room.DoorsCount; i++)
		{
			Entity* roomDoor = Entity_Get(currentRoom->Data.Room.Doors[i]);
			Entity* doorInteract = Entity_Get(roomDoor->Data.Door.InteractHandle);

			Entity* oppositeRoom = currentRoom->Handle == roomDoor->Data.Door.RoomA
				? Entity_Get(roomDoor->Data.Door.RoomB)
				: Entity_Get(roomDoor->Data.Door.RoomA);

			// GoTo Opposite Room
			if (roomDoor->Data.Door.IsOpen)
			{
				AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
				node->Action.Type = AIActionType_Move;
				node->Action.Move.Target = oppositeRoom->Handle;

				ADD_NODE_TO_LIST();
			}

			// GoTo Door
			{
				AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
				node->Action.Type = AIActionType_Move;
				node->Action.Move.Target = doorInteract->Handle;

				ADD_NODE_TO_LIST();
			}

			glm::vec3 agentToDoorVector = doorInteract->WorldTRS[3] - agent->WorldTRS[3];
			f32 distanceToDoorInteract = glm::length(agentToDoorVector);

			if (distanceToDoorInteract <= agent->InteractionRange)
			{
				// CloseDoor
				if (roomDoor->Data.Door.IsOpen)
				{
					AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
					node->Action.Type = AIActionType_Interact;
					node->Action.Interact.Target = doorInteract->Handle;
					node->Action.Interact.Params[0].Bool = 0;

					ADD_NODE_TO_LIST();
				}
				// OpenDoor
				else
				{
					AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
					node->Action.Type = AIActionType_Interact;
					node->Action.Interact.Target = doorInteract->Handle;
					node->Action.Interact.Params[0].Bool = 1;

					ADD_NODE_TO_LIST();
				}
			}
		}
	}

	// AVBADGADSFGLDHGSDKJLGHKLSDJHGKJSDHg
	ModelNode* entityNode = roomNode->Room.Entities.First;
	while (entityNode != nullptr)
	{
		Entity* roomEntity = Entity_Get(entityNode->Entity.Handle);

		glm::vec3 agentToEntityVector = roomEntity->WorldTRS[3] - agent->WorldTRS[3];
		f32 distanceToEntity = glm::length(agentToEntityVector);
		bool withinInteractionRange = distanceToEntity <= agent->InteractionRange;

		switch (roomEntity->Type)
		{
			case EntityType_Interact:
			{
				if (withinInteractionRange)
				{
					bool lightsOn = false;
					{
						for (i32 i = 0; i < INTERACT_PARAM_COUNT; i++)
						{
							Entity* light = Entity_Get(roomEntity->Data.Interact.ParamsStatic[i].Entity);
							if (light->Handle != ENTITY_NIL_HANDLE)
							{
								lightsOn = light->Enabled;
								break;
							}
						}
					}

					// TurnOffLights
					if (lightsOn)
					{
						AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
						node->Action.Type = AIActionType_Interact;
						node->Action.Interact.Target = roomEntity->Handle;
						node->Action.Interact.Params[0].Bool = 0;

						ADD_NODE_TO_LIST();
					}
					// TurnOnLights
					else
					{
						AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
						node->Action.Type = AIActionType_Interact;
						node->Action.Interact.Target = roomEntity->Handle;
						node->Action.Interact.Params[0].Bool = 1;

						ADD_NODE_TO_LIST();
					}
				}
			}
			break;

			case EntityType_Prop:
			{
				if (withinInteractionRange)
				{
					// TakeProp
					if (agent->HeldProp == ENTITY_NIL_HANDLE)
					{
						AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
						node->Action.Type = AIActionType_TakeProp;
						node->Action.TakeProp.Prop = roomEntity->Handle;

						ADD_NODE_TO_LIST();
					}
				}
			}
			break;
		}

		// GoTo Entity
		if (roomEntity->Handle != agent->HeldProp)
		{
			AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
			node->Action.Type = AIActionType_Move;
			node->Action.Move.Target = roomEntity->Handle;

			ADD_NODE_TO_LIST();
		}

		entityNode = entityNode->Entity.Next;
	}
#undef ADD_NODE_TO_LIST

	return list;
}

LLMConversation* LLMPlanner_StartDevisingNextAction(EntityHandle agentHandle)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	Entity* agent = Entity_Get(agentHandle);
	Assert(HAS_FLAGS(agent->Components, EntityComponent_AI));

	Entity* agentRoom = Entity_Get(Entity_FindRoom(agent->Handle));
	String state = Str_Format(g_GameMemory.FrameArena, "You are currently standing in the %S and holding %S.", agentRoom->Name, agent->HeldProp == ENTITY_NIL_HANDLE ? STR("nothing") : Str_Format(g_GameMemory.FrameArena, "%S [%u]", Entity_Get(agent->HeldProp)->Name, Entity_Get(agent->HeldProp)->Handle));
	String question = STR("Your current goal is to explore rooms and move all cardboard boxes into the Hallway. What action should you perform next?");

	LLMConversation* conversation = LLM_Conversation_Create(1.0f, true, false, false);
	{
#if 0
		Desicion_Choice_AddOption(&conversation->Options, STR("A"), STR("Go to"), STR("Preconditions: the target entity has to be reachable without going through closed doors"));
		Desicion_Choice_AddOption(&conversation->Options, STR("B"), STR("Open door"), STR("Preconditions: you are standing near the door entity"));
		Desicion_Choice_AddOption(&conversation->Options, STR("C"), STR("Close door"), STR("Preconditions: you are standing near the door entity"));
		Desicion_Choice_AddOption(&conversation->Options, STR("D"), STR("Turn on lights"), STR("Preconditions: you are standing near the lights switch entity"));
		Desicion_Choice_AddOption(&conversation->Options, STR("E"), STR("Turn off lights"), STR("Preconditions: you are standing near the lights switch entity"));
		Desicion_Choice_AddOption(&conversation->Options, STR("F"), STR("Pick up prop"), STR("Preconditions: you aren't already holding a prop. Effects: the prop is in your hands, you can't pick up anything else"));
		Desicion_Choice_AddOption(&conversation->Options, STR("G"), STR("Drop prop"), STR("Preconditions: you are holding a prop"));
#endif

		AIActionList availableActions = LLMPlanner_GetAvailableActions(agent->Handle);

		char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
#define CHAR_LABEL Str(alphabet + conversation->Options.Count, 1)

		// Add all possible options
		for (AIActionNode* actionNode = availableActions.First;
			actionNode != nullptr;
			actionNode = actionNode->Next)
		{
			AIAction* action = &actionNode->Action;

			String label = CHAR_LABEL;
			String key = String{};
			String description = String{};

			switch (action->Type)
			{
				case AIActionType_Move:
				{
					Entity* target = Entity_Get(action->Move.Target);
					
					if (target->Type == EntityType_Interact && target->Data.Interact.Type == InteractType_Door)
					{
						Entity* door = Entity_Get(target->Data.Interact.ParamsStatic[0].Entity);
						EntityHandle currentRoom = Entity_FindRoom(agent->Handle);
						Entity* oppositeRoom = currentRoom == door->Data.Door.RoomA
							? Entity_Get(door->Data.Door.RoomB)
							: Entity_Get(door->Data.Door.RoomA);

						key = Str_Format(g_GameMemory.FrameArena, "Go to door to %S", oppositeRoom->Name);
					}
					else if (target->Type == EntityType_Prop)
					{
						key = Str_Format(g_GameMemory.FrameArena, "Go to %S [%u]", target->Name, target->Handle);
					}
					else
					{
						key = Str_Format(g_GameMemory.FrameArena, "Go to %S", target->Name);
					}
				}
				break;

				case AIActionType_Interact:
				{
					Entity* target = Entity_Get(action->Move.Target);
					Assert(target->Type == EntityType_Interact);

					switch (target->Data.Interact.Type)
					{
						case InteractType_Door:
						{
							Entity* door = Entity_Get(target->Data.Interact.ParamsStatic[0].Entity);
							EntityHandle currentRoom = Entity_FindRoom(target->Handle);
							Entity* oppositeRoom = currentRoom == door->Data.Door.RoomA
								? Entity_Get(door->Data.Door.RoomB)
								: Entity_Get(door->Data.Door.RoomA);

							key = door->Data.Door.IsOpen
								? Str_Format(g_GameMemory.FrameArena, "Close door to %S", oppositeRoom->Name)
								: Str_Format(g_GameMemory.FrameArena, "Open door to %S", oppositeRoom->Name);
						}
						break;

						case InteractType_LightSwitch:
						{
							bool enableLights = target->Data.Interact.ParamsDynamic[0].Bool;

							key = enableLights
								? Str_Format(g_GameMemory.FrameArena, "Turn on %S", target->Name)
								: Str_Format(g_GameMemory.FrameArena, "Turn off %S", target->Name);
						}
						break;
					}
				}
				break;

				case AIActionType_TakeProp:
				{
					Entity* target = Entity_Get(action->Move.Target);

					key = Str_Format(g_GameMemory.FrameArena, "Pick up %S [%u]", target->Name, target->Handle);
					description = STR("Preconditions: you aren't already holding a prop. Effects: the prop is in your hands, you can't pick up anything else");
				}
				break;

				case AIActionType_DropProp:
				{
					key = STR("Drop held prop");
				}
				break;
			}

			Desicion_Choice_AddOption(&conversation->Options, label, key, description);
		}

#undef CHAR_LABEL

		// TODO(yarik): Move into refactored(or special) AppendStage
		String prompt = Desicion_Choice_FormatPrompt(state, question, &conversation->Options, g_GameMemory.PermanentArena);

		LLM_Conversation_AppendStage(conversation, STR("Decision Making"), prompt, LLMRole_User, LLMStageFlags_None);
	}

	conversation->Next = (LLMConversation*)agent->AI.History;
	agent->AI.History = conversation;

	LLM_SubmitConversation(conversation);

	return conversation;
}

LLMConversation* LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction, String failureReason)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	Entity* agent = Entity_Get(entityHandle);
	Assert(HAS_FLAGS(agent->Components, EntityComponent_AI));

	LLMConversation* conversation = LLM_Conversation_Create(-1.0f, false, true, true);
	{
		if (agent->AI.UseStrategy)
		{
			String systemPrompt = Str_Format(g_GameMemory.FrameArena, "%S" "%S", g_PlanningSystemPromptCommon, g_PlanningStrategySystemPrompt);
			LLM_Conversation_AppendStage(conversation, STR("Decoding System Prompt"), systemPrompt, LLMRole_System, LLMStageFlags_DecodeOnly);

			String planningPrompt = LLMPlanner_PreparePlanPrompt(entityHandle, agent->AI.Strategy, false, failedAction, failureReason);
			LLM_Conversation_AppendStage(conversation, STR("Planning"), planningPrompt, LLMRole_User, LLMStageFlags_DisableThinkingPF);
		}
		else
		{
			String systemPrompt = Str_Format(g_GameMemory.FrameArena, 
				"%S" 
				"%S"
				"Goal: "
				"%S",
				g_PlanningSystemPromptCommon, 
				g_PlanningSimpleSystemPrompt,
				agent->AI.Goal);
			LLM_Conversation_AppendStage(conversation, STR("Decoding System Prompt"), systemPrompt, LLMRole_System, LLMStageFlags_DecodeOnly);

			String planningPrompt = LLMPlanner_PreparePlanPrompt(entityHandle, String{}, false, failedAction, failureReason);
			LLM_Conversation_AppendStage(conversation, STR("Planning"), planningPrompt, LLMRole_User, LLMStageFlags_None);
		}

		LLM_Conversation_AppendStage(conversation, STR("Formalizing"), g_FormalizationPrompt, LLMRole_User, LLMStageFlags_Grammar);
	}

	conversation->Next = (LLMConversation*)agent->AI.History;
	agent->AI.History = conversation;
	
	LLM_SubmitConversation(conversation);

	return conversation;
}

LLMConversation* LLMPlanner_StartDevisingStrategyFor(EntityHandle entityHandle)
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
	Entity* agent = Entity_Get(entityHandle);
	Assert(HAS_FLAGS(agent->Components, EntityComponent_AI));

	LLMConversation* conversation = LLM_Conversation_Create(-1.0f, false, true, false);
	{
		String systemRaw = LLMPlanner_PrepareStrategyPrompt(entityHandle, agent->AI.Goal);
		LLM_Conversation_AppendStage(conversation, STR("Decoding System Prompt"), systemRaw, LLMRole_System, LLMStageFlags_DecodeOnly);

		String worldStatePrompt = LLMPlanner_SerializeWorldModel(entityHandle);
		LLM_Conversation_AppendStage(conversation, STR("Devising Strategy"), worldStatePrompt, LLMRole_User, LLMStageFlags_None);
	}

	conversation->Next = (LLMConversation*)agent->AI.History;
	agent->AI.History = conversation;

	LLM_SubmitConversation(conversation);

	return conversation;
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
					Entity* targetEntity = Entity_Get(action->Move.Target);
					
					glm::vec3 targetPosition = glm::vec3(targetEntity->WorldTRS[3].x, 0, targetEntity->WorldTRS[3].z);
					
					if (targetEntity->Type == EntityType_Room)
					{
#if 1
						EntityHandle entityRoom = Entity_FindRoom(glm::vec2(entity->WorldTRS[3].x, entity->WorldTRS[3].z));

						if (targetEntity->Handle != entityRoom)
						{
							for (i32 i = 0; i < targetEntity->Data.Room.DoorsCount; i++)
							{
								Entity* door = Entity_Get(targetEntity->Data.Room.Doors[i]);
								Entity* doorParent = Entity_Get(door->Parent);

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

						glm::vec3 finalPathPoint = entity->AI.CurrentPath.Positions[entity->AI.CurrentPath.Count-1];
						Debug_Arrow(finalPathPoint, finalPathPoint + glm::vec3(0.0f, 2.0f, 0.0f), blue, 0.175f, 0.0f);
						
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
					if (door->Data.Door.IsOpen != shouldOpen)
					{
						// Start Animation
						if (!door->Data.Door.IsChangingState)
						{
							Entity_InteractWithDoor(door->Handle);
						}

						return AI_PlayActionResult_Yield;
					}

					return AI_PlayActionResult_Success;
				}
				break;

				case InteractType_LightSwitch:
				{
					interact->Data.Interact.ParamsDynamic[0] = action->Interact.Params[0];
					Entity_InteractWithLightSwitch(interact->Handle);

					return AI_PlayActionResult_Success;
				}
				break;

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
				*failureReason = Str_Format(g_GameMemory.FrameArena, "Already holding a prop %S [%u].", heldProp->Name, heldProp->Handle);
				return AI_PlayActionResult_Failure;
			}

			if (prop->Type != EntityType_Prop)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR,
					"Entity " STR_FMT " [%u] tried to take entity " STR_FMT " [%u] of type " STR_FMT,
					STR_ARG(entity->Name), entity->Handle, STR_ARG(prop->Name), prop->Handle, STR_ARG(EntityType_ToString(prop->Type)));

				*failureReason = Str_Format(g_GameMemory.FrameArena, "Can't take entity of type %S! Only entities of Prop type are allowed to be picked up!", EntityType_ToString(prop->Type));
				return AI_PlayActionResult_Failure;
			}

			// NOTE(yarik): At this point, we just have started or are picking up a prop

			// Start Animation
			if (!prop->Data.Prop.IsAnimating)
			{
				Entity_TakeProp(entity->Handle, prop->Handle);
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

			Entity_DropProp(entity->Handle);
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
	if (entity->AI.UseStrategy && entity->AI.Strategy.Size < 1) return AI_TickPlanResult_NoStrategy;

	AIPlan* plan = entity->AI.Plan;
	if (plan == nullptr) return AI_TickPlanResult_NoPlan;
	Assert(plan->ActionCount > 0 && "Sanity Check");

	AIAction* currentAction = &plan->Actions[plan->CurrentAction.Index];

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

void AI_Update()
{
	LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* entity = Entity_Get(iterator.Current);
		if (!HAS_FLAGS(entity->Components, EntityComponent_AI) || !entity->AI.IsActive)
		{
			continue;
		}

		// FIXME(yarik): Remove after tests
		static bool fired = false;
		if (!fired && entity->AI.CurrentConversation == nullptr)
		{
			entity->AI.CurrentConversation = LLMPlanner_StartDevisingNextAction(entity->Handle);
			fired = true;
		}

		LLMConversation* currentConversation = (LLMConversation*)entity->AI.CurrentConversation;
		SDL_LockSpinlock(&currentConversation->Lock);
		{
			LLMStage* lastStage = currentConversation->LastStage;
			if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
			{
				Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
				thinkingAnimation->Enabled = false;
			}
		}
		SDL_UnlockSpinlock(&currentConversation->Lock);
#if 0
		if (entity->AI.Goal.Size == 0)
		{
			//entity->AI.Goal = STR("Bring all boxes from Lab1 to Hallway.")
			entity->AI.Goal = STR("Explore all rooms. After all room have been explored, bring all found cardboard boxes into Hallway and drop them there. You can only pick up ONE box at a time. Your goal is to have all cardboard boxes in the Hallway.");
		}

		String failureReason = String{};
		AI_TickPlanResult result = AI_TickPlan(entity->Handle, &failureReason);
		if (result == AI_TickPlanResult_Continue)
		{
			continue;
		}

		switch (result)
		{
			case AI_TickPlanResult_NoStrategy:
			{
				if (entity->AI.CurrentConversation == nullptr)
				{
					entity->AI.CurrentConversation = LLMPlanner_StartDevisingStrategyFor(entity->Handle);
				}
				else
				{
					LLMConversation* currentConversation = (LLMConversation*)entity->AI.CurrentConversation;
					SDL_LockSpinlock(&currentConversation->Lock);
					LLMStage* lastStage = currentConversation->LastStage;
					if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
					{
						entity->AI.Strategy = lastStage->CleanResponse;
						entity->AI.CurrentConversation = nullptr;
					}
					SDL_UnlockSpinlock(&currentConversation->Lock);
				}
			}
			break;

			case AI_TickPlanResult_FinishedPlan:
			{
				Assert(entity->AI.Plan != nullptr && "Sanity Check");

				LLMConversation* currentConversation = (LLMConversation*)entity->AI.CurrentConversation;
				Assert(currentConversation != nullptr);
				
				SDL_Log("Conversation size in tokens: %llu", currentConversation->FullResponse.Size);

				String planningPrompt = LLMPlanner_PreparePlanPrompt(entity->Handle, String{}, true, nullptr, String{});
				LLM_Conversation_AppendStage(currentConversation, STR("Planning"), planningPrompt, LLMRole_User, LLMStageFlags_None);
				LLM_Conversation_AppendStage(currentConversation, STR("Formalizing"), g_FormalizationPrompt, LLMRole_User, LLMStageFlags_Grammar);

				Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
				thinkingAnimation->Enabled = true;

				Pool_Free(planner->PlanPool, entity->AI.Plan);
				entity->AI.Plan = nullptr;
			}
			break;

			case AI_TickPlanResult_NoPlan:
			{
				Assert(entity->AI.Plan == nullptr && "Sanity Check");
				if (entity->AI.CurrentConversation == nullptr) // start devising
				{
					entity->AI.CurrentConversation = LLMPlanner_StartDevisingPlanFor(entity->Handle);

					Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
					thinkingAnimation->Enabled = true;
				}
				else // tick untill done
				{
					LLMConversation* currentConversation = (LLMConversation*)entity->AI.CurrentConversation;
					SDL_LockSpinlock(&currentConversation->Lock);
					{
						LLMStage* lastStage = currentConversation->LastStage;
						if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
						{
							Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
							thinkingAnimation->Enabled = false;

							LLMPlanner_ParsingResult result = LLMPlanner_ParseResponse(lastStage->Response);
							entity->AI.Plan = result.Plan;
							//entity->AI.Progress = Str_Copy(result.Progress, g_GameMemory.PermanentArena);
							//entity->AI.CurrentConversation = nullptr;
						}
					}
					SDL_UnlockSpinlock(&currentConversation->Lock);
				}
			}
			break;

			case AI_TickPlanResult_FailedAction:
			{
				Assert(entity->AI.Plan != nullptr && "Sanity Check");

				AIAction failedAction = entity->AI.Plan->Actions[entity->AI.Plan->CurrentAction.Index];
				LLMConversation* currentConversation = (LLMConversation*)entity->AI.CurrentConversation;
				Assert(currentConversation != nullptr);
								
				String planningPrompt = LLMPlanner_PreparePlanPrompt(entity->Handle, String{}, false, &failedAction, failureReason);
				LLM_Conversation_AppendStage(currentConversation, STR("Planning"), planningPrompt, LLMRole_User, LLMStageFlags_None);
				LLM_Conversation_AppendStage(currentConversation, STR("Formalizing"), g_FormalizationPrompt, LLMRole_User, LLMStageFlags_Grammar);

				Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
				thinkingAnimation->Enabled = true;

				Pool_Free(planner->PlanPool, entity->AI.Plan);
				entity->AI.Plan = nullptr;
			}
			break;

			default:
				break;
		}
#endif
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