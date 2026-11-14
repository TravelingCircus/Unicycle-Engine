#include "LLMPlanner.h"
#include "Entity.h"
#include "DecisionModel.h"
#include <SDL3/SDL_Log.h>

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

static String LLMPlanner_SerializeWorldModel(EntityHandle entityHandle)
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

String LLMPlanner_PrepareStrategyPrompt(EntityHandle entityHandle, String goal)
{
	String outStr{};

	outStr = Str_Format(g_GameMemory.FrameArena, "%S\nGoal: %S",
		g_StrategyPrompt,
		goal);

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

LLMConversation* LLMPlanner_StartDevisingStrategyFor(EntityHandle entityHandle)
{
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

LLMConversation* LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction, String failureReason)
{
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

LLMPlanner_ParsingResult LLMPlanner_ParseResponse(String response)
{
	LLMPlanner_ParsingResult result;

	AI* ai = (AI*)g_GameMemory.AI;

	result.Plan = (AIPlan*)Pool_Alloc(ai->PlanPool, sizeof(AIPlan));
	MemoryZero(result.Plan, sizeof(AIPlan));

	HashMap* typeNameToNum = HashMap_Create(g_GameMemory.FrameArena);
	HashMap_Add_Str_U64(typeNameToNum, STR("Idle"), AIActionType_Idle);
	HashMap_Add_Str_U64(typeNameToNum, STR("GoTo"), AIActionType_Move);
	HashMap_Add_Str_U64(typeNameToNum, STR("TakeProp"), AIActionType_TakeProp);
	HashMap_Add_Str_U64(typeNameToNum, STR("DropProp"), AIActionType_DropProp);
	HashMap_Add_Str_U64(typeNameToNum, STR("LockDoor"), AIActionType_LockDoor);
	HashMap_Add_Str_U64(typeNameToNum, STR("UnlockDoor"), AIActionType_UnlockDoor);
	HashMap_Add_Str_U64(typeNameToNum, STR("OpenDoor"), AIActionType_OpenDoor);
	HashMap_Add_Str_U64(typeNameToNum, STR("CloseDoor"), AIActionType_CloseDoor);
	HashMap_Add_Str_U64(typeNameToNum, STR("TurnOnLights"), AIActionType_TurnLightsOn);
	HashMap_Add_Str_U64(typeNameToNum, STR("TurnOffLights"), AIActionType_TurnLightsOff);

	StringList responseLines = Str_Split(response, STR("\n"), g_GameMemory.FrameArena);

	bool insertMoveAction = false;

	// Parse Actions
	{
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
				case AIActionType_TakeProp:
				case AIActionType_LockDoor:
				case AIActionType_UnlockDoor:
				case AIActionType_OpenDoor:
				case AIActionType_CloseDoor:
				case AIActionType_TurnLightsOn:
				case AIActionType_TurnLightsOff:
				{
					insertMoveAction = action->Type != AIActionType_Move;

					// Target
					{
						EntityHandle targetHandle = ENTITY_NIL_HANDLE;
						String targetString = Str_List_PopFront(&actionParts)->String;
						if (targetString.Size > 0 && Char_IsDigit(targetString.Data[0], 10))
						{
							targetHandle = Str_ToU64(targetString);
						}

						Entity* target = Entity_Get(targetHandle);
						action->Target = target->Handle;
					}
				}
				break;

				case AIActionType_DropProp:
					break;
			}

			if (insertMoveAction)
			{
				// move (copy) the action parsed above to the next slot 
				result.Plan->Actions[result.Plan->ActionCount+1] = result.Plan->Actions[result.Plan->ActionCount];

				Entity* target = Entity_Get(action->Target);

				action->Type = AIActionType_Move;
				action->Target = target->Handle;
				
				result.Plan->ActionCount++;
			}

			result.Plan->ActionCount++;
		}
	}

	Assert(result.Plan->ActionCount > 0);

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

struct LLMPlanner_SerializeAIAction_Result
{
	String Key;
	String Description;
};

static LLMPlanner_SerializeAIAction_Result LLMPlanner_SerializeAIAction(AIAction* action)
{
	LLMPlanner_SerializeAIAction_Result result = LLMPlanner_SerializeAIAction_Result{};

	switch (action->Type)
	{
		case AIActionType_Move:
		{
			Entity* target = Entity_Get(action->Target);

			if (target->Type == EntityType_Interact && target->Data.Interact.Type == InteractType_Door)
			{
				Entity* door = Entity_Get(target->Data.Interact.ParamsStatic[0].Entity);
				Entity* roomA = Entity_Get(door->Data.Door.RoomA);
				Entity* roomB = Entity_Get(door->Data.Door.RoomB);

				result.Key = Str_Format(g_GameMemory.FrameArena, "Go to Door (between %S and %S)", roomA->Name, roomB->Name);
			}
			else if (target->Type == EntityType_Interact && target->Data.Interact.Type == InteractType_LightSwitch)
			{
				Entity* lightSwitchRoom = Entity_Get(Entity_FindRoom(target->Handle));

				result.Key = Str_Format(g_GameMemory.FrameArena, "Go to Light Switch (%S)", lightSwitchRoom->Name);
			}
			else if (target->Type == EntityType_Prop)
			{
				result.Key = Str_Format(g_GameMemory.FrameArena, "Go to %S [%u]", PropType_ToString(target->Data.Prop.Type), target->Handle);
			}
			else
			{
				result.Key = Str_Format(g_GameMemory.FrameArena, "Go to %S", target->Name);
			}

			result.Description = STR("Move yourself to the target");
		}
		break;

		case AIActionType_TakeProp:
		{
			Entity* prop = Entity_Get(action->Target);

			result.Key = Str_Format(g_GameMemory.FrameArena, "Pick up %S [%u]", prop->Name, prop->Handle);

			result.Description = Str_Format(g_GameMemory.FrameArena, "You are standing near the %S and are able to pick up it", PropType_ToString(prop->Data.Prop.Type));
		}
		break;

		case AIActionType_DropProp:
		{
			result.Key = Str_Format(g_GameMemory.FrameArena, "Drop held item");
			result.Description = STR("The item will fall down to the floor of the current room");
		}
		break;

		case AIActionType_LockDoor:
		case AIActionType_UnlockDoor:
		{
			Entity* target = Entity_Get(action->Target);
			Assert(target->Type == EntityType_Interact);
			Assert(target->Data.Interact.Type == InteractType_Door);

			Entity* door = Entity_Get(target->Data.Interact.ParamsStatic[0].Entity);
			Entity* roomA = Entity_Get(door->Data.Door.RoomA);
			Entity* roomB = Entity_Get(door->Data.Door.RoomB);

			bool lockDoor = action->Type == AIActionType_LockDoor;

			result.Key = lockDoor
				? Str_Format(g_GameMemory.FrameArena, "Lock Door (between %S and %S)", roomA->Name, roomB->Name)
				: Str_Format(g_GameMemory.FrameArena, "Unlock Door (between %S and %S)", roomA->Name, roomB->Name);

			result.Description = Str_Format(g_GameMemory.FrameArena, "You are standing near the door and are able to %S it", lockDoor ? STR("lock") : STR("unlock"));
		}
		break;

		case AIActionType_OpenDoor:
		case AIActionType_CloseDoor:
		{
			Entity* target = Entity_Get(action->Target);
			Assert(target->Type == EntityType_Interact);
			Assert(target->Data.Interact.Type == InteractType_Door);

			Entity* door = Entity_Get(target->Data.Interact.ParamsStatic[0].Entity);
			Entity* roomA = Entity_Get(door->Data.Door.RoomA);
			Entity* roomB = Entity_Get(door->Data.Door.RoomB);

			bool openDoor = action->Type == AIActionType_OpenDoor;

			result.Key = openDoor
				? Str_Format(g_GameMemory.FrameArena, "Open Door (between %S and %S)", roomA->Name, roomB->Name)
				: Str_Format(g_GameMemory.FrameArena, "Close Door (between %S and %S)", roomA->Name, roomB->Name);

			result.Description = Str_Format(g_GameMemory.FrameArena, "You are standing near the door and are able to %S with it", openDoor ? STR("open") : STR("close"));
		}
		break;

		case AIActionType_TurnLightsOn:
		case AIActionType_TurnLightsOff:
		{
			Entity* target = Entity_Get(action->Target);
			Assert(target->Type == EntityType_Interact);
			Assert(target->Data.Interact.Type == InteractType_LightSwitch);

			Entity* lightSwitchRoom = Entity_Get(Entity_FindRoom(target->Handle));

			bool enableLights = action->Type == AIActionType_TurnLightsOn;

			result.Key = enableLights
				? Str_Format(g_GameMemory.FrameArena, "Turn on Light Switch (%S)", lightSwitchRoom->Name)
				: Str_Format(g_GameMemory.FrameArena, "Turn off Light Switch (%S)", lightSwitchRoom->Name);

			result.Description = STR("You are standing near the light switch and are able to interact with it");
		}
		break;
	}

	return result;
}

String LLMPlanner_SerializeWorldModelForDecisionChoice(EntityHandle agentHandle)
{
	Entity* agent = Entity_Get(agentHandle);
	WorldModel* worldModel = &agent->AI.WorldModel;

	String outStr = String{};

	if (agent->AI.ActionsPlayed > 0)
	{
		outStr = Str_Format(g_GameMemory.FrameArena, "%S " "Recently performed actions: {", outStr);

		for (i32 i = 0; i < Min(agent->AI.ActionsPlayed, ENTITY_AI_MAX_RECENT_ACTIONS_COUNT); i++)
		{
			AIAction* recentAction = agent->AI.RecentActions + i;
			LLMPlanner_SerializeAIAction_Result serializedAction = LLMPlanner_SerializeAIAction(recentAction);
			outStr = Str_Format(g_GameMemory.FrameArena, "%S " "- %S;", outStr, serializedAction.Key);
		}
		outStr = Str_Format(g_GameMemory.FrameArena, "%S " "}.", outStr);
	}

	// Self Info
	{
		Entity* heldProp = Entity_Get(agent->HeldProp);		
		String heldPropString = heldProp->Handle == ENTITY_NIL_HANDLE
			? STR("nothing")
			: Str_Format(g_GameMemory.FrameArena, "%S [%u]", heldProp->Name, heldProp->Handle);

		Entity* currentRoom = Entity_Get(worldModel->CurrentRoom->Room.Handle);
		outStr = Str_Format(g_GameMemory.FrameArena,
			"%S " "You are currently standing in the %S room and holding %S in your hands.",
			outStr, currentRoom->Name, heldPropString);
	}

	// World Model
	outStr = Str_Format(g_GameMemory.FrameArena, "%S " "Current information about the World: {", outStr);

	// Start with Current Room, so it will always be first in the list
	bool firstIteration = true;
	ModelNode* roomNode = worldModel->CurrentRoom;
	while (roomNode != nullptr)
	{
		Entity* room = Entity_Get(roomNode->Room.Handle);

		outStr = Str_Format(g_GameMemory.FrameArena, "%S " "Room %S [%u]: {", outStr, room->Name, room->Handle);

		outStr = Str_Format(g_GameMemory.FrameArena, "%S " "%S;", outStr, roomNode->Room.Visited ? STR("Visited") : STR("Not Visited"));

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
					? Str_Format(g_GameMemory.FrameArena, "%S " "Lights are ON;", outStr)
					: Str_Format(g_GameMemory.FrameArena, "%S " "Lights are OFF;", outStr);
			}

			lightSwitchNode = lightSwitchNode->Entity.Next;
		}

		// Print Room Entities
		if (roomNode->Room.Visited)
		{
			ModelNode* roomEntityNode = roomNode->Room.Entities.First;
			if (roomEntityNode == nullptr)
			{
				outStr = Str_Format(g_GameMemory.FrameArena, "%S " "There are no entities in the %S.", outStr, room->Name);
			}
			else
			{
				outStr = Str_Format(g_GameMemory.FrameArena, "%S " "Entities in the %S: {", outStr, room->Name);

				while (roomEntityNode != nullptr)
				{
					Entity* roomEntity = Entity_Get(roomEntityNode->Entity.Handle);

					if (roomEntity->Handle != agent->HeldProp
						&& !(roomEntity->Type == EntityType_Interact && roomEntity->Data.Interact.Type == InteractType_Door))
					{
						outStr = roomEntity->Type == EntityType_Interact
							? Str_Format(g_GameMemory.FrameArena, "%S " "- %S [%u],", outStr, InteractType_ToString(roomEntity->Data.Interact.Type), roomEntity->Handle)
							: Str_Format(g_GameMemory.FrameArena, "%S " "- %S [%u],", outStr, PropType_ToString(roomEntity->Data.Prop.Type), roomEntity->Handle);
					}

					roomEntityNode = roomEntityNode->Entity.Next;
				}
				
				outStr = Str_Format(g_GameMemory.FrameArena, "%S " "}", outStr);
			}
		}

		outStr = Str_Format(g_GameMemory.FrameArena, "%S " "},", outStr);
		
		// Choose next room & skip the current from RoomList
		do
		{
			roomNode = firstIteration
				? worldModel->RoomList
				: roomNode->Room.Next;

			firstIteration = false;
		} while (roomNode == worldModel->CurrentRoom);
	}

	outStr = Str_Format(g_GameMemory.FrameArena, "%S " "Connections between rooms: {", outStr);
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
					"%S "
					"- %S [%u] and %S [%u] via %S %S [%u],",
					outStr,
					room->Name, room->Handle, oppositeRoom->Name, oppositeRoom->Handle, doorStatus, doorType, door->Data.Door.InteractHandle);
			}
		}

		// Choose next room & skip the current from RoomList
		roomNode = roomNode->Room.Next;
	}

	outStr = Str_Format(g_GameMemory.FrameArena, "%S " "}}.", outStr);

	return outStr;
}

String LLMPlanner_SerializeWorldModelForDecisionChoice_JSON(EntityHandle agentHandle)
{
	Entity* agent = Entity_Get(agentHandle);
	WorldModel* worldModel = &agent->AI.WorldModel;

	String outStr = STR("{");

	// Goal
	{
		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\"current_goal\": \"%S\",", outStr, agent->AI.Goal);
	}

	// Recent Actions
	if (agent->AI.ActionsPlayed > 0)
	{
		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\"recent_actions\": [", outStr);

		u32 count = Min(agent->AI.ActionsPlayed, ENTITY_AI_MAX_RECENT_ACTIONS_COUNT);

		AIAction* recentActions[ENTITY_AI_MAX_RECENT_ACTIONS_COUNT] = { 0 };
		if (agent->AI.ActionsPlayed > ENTITY_AI_MAX_RECENT_ACTIONS_COUNT)
		{
			for (i32 i = agent->AI.ActionsPlayed-1, p = count-1; p >= 0; i--, p--)
			{
				recentActions[p] = agent->AI.RecentActions + (i % ENTITY_AI_MAX_RECENT_ACTIONS_COUNT);
			}
		}
		else
		{
			for (i32 i = 0; i < count; i++)
			{
				recentActions[i] = agent->AI.RecentActions + i;
			}
		}

		for (i32 i = 0; i < count; i++)
		{
			AIAction* recentAction = recentActions[i];
			LLMPlanner_SerializeAIAction_Result serializedAction = LLMPlanner_SerializeAIAction(recentAction);
			
			if (i == 0)
			{
				if (count == 1)
				{
					outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\"%S\"],", outStr, serializedAction.Key);
				}
				else
				{
					outStr = Str_Format(g_GameMemory.FrameArena, "%S" "\"%S\",", outStr, serializedAction.Key);
				}
			}
			else if (i == (count -1))
			{
				outStr = Str_Format(g_GameMemory.FrameArena, "%S " "\"%S\"],", outStr, serializedAction.Key);
			}
			else
			{
				outStr = Str_Format(g_GameMemory.FrameArena, "%S " "\"%S\",", outStr, serializedAction.Key);
			}
		}
	}

	// Self Info
	{
		Entity* currentRoom = Entity_Get(worldModel->CurrentRoom->Room.Handle);
		outStr = Str_Format(g_GameMemory.FrameArena, "%S " "\"current_room\": \"%S\",", outStr, currentRoom->Name);
		
		Entity* heldProp = Entity_Get(agent->HeldProp);
		if (heldProp->Handle == ENTITY_NIL_HANDLE)
		{
			outStr = Str_Format(g_GameMemory.FrameArena, "%S " "\"currently_held_item\": null,", outStr);
		}
		else
		{
			if (heldProp->Type == EntityType_Prop && heldProp->Data.Prop.Type == PropType_Key)
			{
				String unlocks = String{};
				{
					Entity* key = heldProp;
					if (key->Data.Prop.Key.TargetDoor == ENTITY_NIL_HANDLE)
					{
						unlocks = STR("Any Door");
					}
					else
					{
						Entity* door = Entity_Get(key->Data.Prop.Key.TargetDoor);
						Assert(door->Type == EntityType_Door);

						Entity* roomA = Entity_Get(door->Data.Door.RoomA);
						Entity* roomB = Entity_Get(door->Data.Door.RoomB);

						unlocks = Str_Format(g_GameMemory.FrameArena, "Door between %S and %S", roomA->Name, roomB->Name);
					}
				}

				outStr = Str_Format(g_GameMemory.FrameArena,
					"%S "
					"\"currently_held_item\": "
					"{"
					"\"type\": \"%S\", "
					"\"id\": %u, "
					"\"unlocks\": \"%S\""
					"},",
					outStr,
					PropType_ToString(heldProp->Data.Prop.Type),
					heldProp->Handle,
					unlocks);
			}
			else
			{
				outStr = Str_Format(g_GameMemory.FrameArena,
					"%S "
					"\"currently_held_item\": "
					"{"
					"\"type\": \"%S\", "
					"\"id\": %u"
					"},",
					outStr,
					PropType_ToString(heldProp->Data.Prop.Type),
					heldProp->Handle);
			}
		} 
	}

	// World Model
	outStr = Str_Format(g_GameMemory.FrameArena,
		"%S "
		"\"world_info\": {"
		"\"rooms\": [",
		outStr);

	// Start with Current Room, so it will always be first in the list
	bool firstIteration = true;
	ModelNode* roomNode = worldModel->CurrentRoom;
	while (roomNode != nullptr)
	{
		Entity* room = Entity_Get(roomNode->Room.Handle);

		if (roomNode->Room.Visited)
		{
			// Check Room Lights
			bool lightsEnabled = false;
			{
				ModelNode* lightSwitchNode = roomNode->Room.Entities.First;
				while (lightSwitchNode != nullptr)
				{
					Entity* lightSwitch = Entity_Get(lightSwitchNode->Entity.Handle);

					if (lightSwitch->Type == EntityType_Interact && lightSwitch->Data.Interact.Type == InteractType_LightSwitch)
					{
						// TODO(yarik): Currently, it always knows the current state of lights. Change to know only observed state?
						for (i32 i = 0; i < INTERACT_PARAM_COUNT; i++)
						{
							Entity* light = Entity_Get(lightSwitch->Data.Interact.ParamsStatic[i].Entity);
							if (light->Handle != ENTITY_NIL_HANDLE)
							{
								lightsEnabled = light->Enabled;
								break;
							}
						}

						break;
					}

					lightSwitchNode = lightSwitchNode->Entity.Next;
				}
			}

			ModelNode* roomEntityNode = roomNode->Room.Entities.First;
			bool entitiesExist = roomEntityNode != nullptr;

			outStr = Str_Format(g_GameMemory.FrameArena,
				"%S "
				"{"
				"\"name\": \"%S\","
				"\"visited\": true,"
				"\"lights_enabled\": %S,"
				"\"entities\": %S",
				outStr, room->Name, lightsEnabled ? STR("true") : STR("false"), entitiesExist ? STR("[") : STR("null"));

			// Print Room Entities
			if (entitiesExist)
			{
				while (roomEntityNode != nullptr)
				{
					Entity* roomEntity = Entity_Get(roomEntityNode->Entity.Handle);

					if (roomEntity->Handle != agent->HeldProp
						&& !(roomEntity->Type == EntityType_Interact && roomEntity->Data.Interact.Type == InteractType_Door))
					{
						String typeString = roomEntity->Type == EntityType_Interact
							? InteractType_ToString(roomEntity->Data.Interact.Type)
							: PropType_ToString(roomEntity->Data.Prop.Type);

						if (roomEntity->Type == EntityType_Prop && roomEntity->Data.Prop.Type == PropType_Key)
						{
							String unlocks = String{};
							{
								Entity* key = roomEntity;
								if (key->Data.Prop.Key.TargetDoor == ENTITY_NIL_HANDLE)
								{
									unlocks = STR("Any Door");
								}
								else
								{
									Entity* door = Entity_Get(key->Data.Prop.Key.TargetDoor);
									Assert(door->Type == EntityType_Door);

									Entity* roomA = Entity_Get(door->Data.Door.RoomA);
									Entity* roomB = Entity_Get(door->Data.Door.RoomB);

									unlocks = Str_Format(g_GameMemory.FrameArena, "Door between %S and %S", roomA->Name, roomB->Name);
								}
							}

							outStr = Str_Format(g_GameMemory.FrameArena,
								"%S "
								"{"
								"\"type\": \"%S\","
								"\"id\": %u,"
								"\"unlocks\": \"%S\""
								"},",
								outStr,
								typeString,
								roomEntity->Handle,
								unlocks
							);
						}
						else
						{
							outStr = Str_Format(g_GameMemory.FrameArena,
								"%S "
								"{"
								"\"type\": \"%S\","
								"\"id\": %u"
								"},",
								outStr,
								typeString,
								roomEntity->Handle
							);
						}
					}

					roomEntityNode = roomEntityNode->Entity.Next;
				}

				// Replace last ',' with array close bracket ']'
				outStr.Data[outStr.Size-1] = ']';
			}
		}
		else
		{
			outStr = Str_Format(g_GameMemory.FrameArena,
				"%S "
				"{"
				"\"name\": \"%S\","
				"\"visited\": false",
				outStr, room->Name);
		}

		outStr = Str_Format(g_GameMemory.FrameArena, "%S" "},", outStr);
		
		// Choose next room & skip the current from RoomList
		do
		{
			roomNode = firstIteration
				? worldModel->RoomList
				: roomNode->Room.Next;

			firstIteration = false;
		} while (roomNode == worldModel->CurrentRoom);
	}

	// Replace last ',' with array close bracket ']'
	outStr.Data[outStr.Size-1] = ']';

	// Print room connections
	outStr = Str_Format(g_GameMemory.FrameArena, "%S, " "\"room_connections\": [", outStr);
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
				String isDoorLocked = door->Data.Door.IsLocked ? STR("true") : STR("false");
				String isDoorOpen = door->Data.Door.IsOpen ? STR("true") : STR("false");
				outStr = Str_Format(g_GameMemory.FrameArena,
					"%S "
					"{"
					"\"room_1\": \"%S\","
					"\"room_2\": \"%S\","
					"\"is_door_locked\": %S,"
					"\"is_door_open\": %S"
					"},",
					outStr,
					room->Name,
					oppositeRoom->Name,
					isDoorLocked,
					isDoorOpen);
			}
		}

		// Choose next room & skip the current from RoomList
		roomNode = roomNode->Room.Next;
	}

	// Replace last ',' with array close bracket ']'
	outStr.Data[outStr.Size-1] = ']';

	outStr = Str_Format(g_GameMemory.FrameArena, "%S " "}}", outStr);

	return outStr;
}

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
				node->Action.Target = oppositeRoom->Handle;

				ADD_NODE_TO_LIST();
			}

			glm::vec3 agentToDoorVector = doorInteract->WorldTRS[3] - agent->WorldTRS[3];
			f32 distanceToDoorInteract = glm::length(agentToDoorVector);

			if (distanceToDoorInteract <= agent->InteractionRange)
			{
				Entity* key = Entity_Get(agent->HeldProp);
				bool agentHasKey =
					key->Handle != ENTITY_NIL_HANDLE
					&& key->Type == EntityType_Prop
					&& key->Data.Prop.Type == PropType_Key
					&& (key->Data.Prop.Key.TargetDoor == ENTITY_NIL_HANDLE
						|| key->Data.Prop.Key.TargetDoor == roomDoor->Handle);

				if (roomDoor->Data.Door.IsLocked)
				{
					// UnlockDoor
					if (agentHasKey)
					{
						AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
						node->Action.Type = AIActionType_UnlockDoor;
						node->Action.Target = doorInteract->Handle;

						ADD_NODE_TO_LIST();
					}
				}
				else
				{
					// LockDoor
					if (agentHasKey)
					{
						AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
						node->Action.Type = AIActionType_LockDoor;
						node->Action.Target = doorInteract->Handle;

						ADD_NODE_TO_LIST();
					}

					// CloseDoor
					if (roomDoor->Data.Door.IsOpen)
					{
						AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
						node->Action.Type = AIActionType_CloseDoor;
						node->Action.Target = doorInteract->Handle;

						ADD_NODE_TO_LIST();
					}
					// OpenDoor
					else
					{
						AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
						node->Action.Type = AIActionType_OpenDoor;
						node->Action.Target = doorInteract->Handle;

						ADD_NODE_TO_LIST();
					}
				}
			}
			else
			{
				// GoTo Door
				{
					AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
					node->Action.Type = AIActionType_Move;
					node->Action.Target = doorInteract->Handle;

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

				// TurnLightsOff
				if (lightsOn)
				{
					AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
					node->Action.Type = AIActionType_TurnLightsOff;
					node->Action.Target = roomEntity->Handle;

					ADD_NODE_TO_LIST();
				}
				// TurnLightsOn
				else
				{
					AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
					node->Action.Type = AIActionType_TurnLightsOn;
					node->Action.Target = roomEntity->Handle;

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
					node->Action.Target = roomEntity->Handle;

					ADD_NODE_TO_LIST();
				}
			}
		}
		break;
		}

		// GoTo Entity
		if (!withinInteractionRange
			&& roomEntity->Handle != agent->HeldProp)
		{
			AIActionNode* node = ALLOC(g_GameMemory.FrameArena, AIActionNode, 1);
			node->Action.Type = AIActionType_Move;
			node->Action.Target = roomEntity->Handle;

			ADD_NODE_TO_LIST();
		}

		entityNode = entityNode->Entity.Next;
	}
#undef ADD_NODE_TO_LIST

	return list;
}

DecisionChoiceOptionList LLMPlanner_GetOptionsFromActions(EntityHandle agentHandle, AIActionList* actionList)
{
	Entity* agent = Entity_Get(agentHandle);

	DecisionChoiceOptionList resultOptions = {};
	resultOptions.DecisionType = DecisionType_Choice;

#if 0
	Desicion_Choice_AddOption(&conversation->Options, STR("A"), STR("Go to"), STR("Preconditions: the target entity has to be reachable without going through closed doors"));
	Desicion_Choice_AddOption(&conversation->Options, STR("B"), STR("Open door"), STR("Preconditions: you are standing near the door entity"));
	Desicion_Choice_AddOption(&conversation->Options, STR("C"), STR("Close door"), STR("Preconditions: you are standing near the door entity"));
	Desicion_Choice_AddOption(&conversation->Options, STR("D"), STR("Turn on lights"), STR("Preconditions: you are standing near the lights switch entity"));
	Desicion_Choice_AddOption(&conversation->Options, STR("E"), STR("Turn off lights"), STR("Preconditions: you are standing near the lights switch entity"));
	Desicion_Choice_AddOption(&conversation->Options, STR("F"), STR("Pick up prop"), STR("Preconditions: you aren't already holding a prop. Effects: the prop is in your hands, you can't pick up anything else"));
	Desicion_Choice_AddOption(&conversation->Options, STR("G"), STR("Drop prop"), STR("Preconditions: you are holding a prop"));
#endif

	char* alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";
#define CHAR_LABEL Str(alphabet + resultOptions.Count, 1)

	// Add all possible options
	for (AIActionNode* actionNode = actionList->First;
		actionNode != nullptr;
		actionNode = actionNode->Next)
	{
		AIAction* action = &actionNode->Action;

		LLMPlanner_SerializeAIAction_Result serializedAction = LLMPlanner_SerializeAIAction(action);

		String label = CHAR_LABEL;
		String key = serializedAction.Key;
		String description = serializedAction.Description;
		Desicion_Choice_AddOption(&resultOptions, label, key, description, action);
	}

#undef CHAR_LABEL

	return resultOptions;
}

LLMConversation* LLMPlanner_StartDevisingNextAction(EntityHandle agentHandle)
{
	Entity* agent = Entity_Get(agentHandle);
	Assert(HAS_FLAGS(agent->Components, EntityComponent_AI));

	LLMConversation* conversation = LLM_Conversation_Create(1.0f, true, false, true);
	{
		Entity* agentRoom = Entity_Get(Entity_FindRoom(agent->Handle));
		String state = LLMPlanner_SerializeWorldModelForDecisionChoice_JSON(agent->Handle);

		AIActionList availableActions = LLMPlanner_GetAvailableActions(agent->Handle);
		DecisionChoiceOptionList options = LLMPlanner_GetOptionsFromActions(agent->Handle, &availableActions);

		LLM_Conversation_AppendStageDecisionChoice(conversation, STR("Decision Making"), state, agent->AI.Question, &options);
	}

	conversation->Next = (LLMConversation*)agent->AI.History;
	agent->AI.History = conversation;

	LLM_SubmitConversation(conversation);

	return conversation;
}