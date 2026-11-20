#pragma once
#include "CommonInclude.h"
#include <glm.hpp>
#include <gtc/quaternion.hpp>

struct AI
{
	Pool* PlanPool;
	Pool* ModelNodePool;
};

void AI_Init(GameMemory* gameMemory);
void AI_Update();

struct EntityModelData
{
	glm::vec3 Position;

	union
	{
		struct
		{
			bool IsAlive;
		} Scientist;
	};
};

struct ModelNode
{
	f32 Timestamp;

	union
	{
		struct
		{
			EntityHandle Handle;
			bool Visited;

			ModelNode* Next;

			struct
			{
				ModelNode* First;
				ModelNode* Last;
				u32 Count;
			} Entities;
		} Room;

		struct
		{
			EntityHandle Handle;
			bool Changed;
						
			ModelNode* Prev;
			ModelNode* Next;

			ModelNode* Old;
			EntityModelData Data;
		} Entity;
	};
};

struct WorldModel
{
	EntityHandle AgentHandle;

	ModelNode* RoomList;
	ModelNode* CurrentRoom;

	String LLMSummary;
};

void WorldModel_UpdateObservations(EntityHandle agentHandle);

enum AIActionType
{
	AIActionType_Invalid,
	AIActionType_Idle,
	AIActionType_Move,
	AIActionType_TakeProp,
	AIActionType_DropProp,
	AIActionType_PackBox,
	AIActionType_UnpackBox,
	AIActionType_LockDoor,
	AIActionType_UnlockDoor,
	AIActionType_OpenDoor,
	AIActionType_CloseDoor,
	AIActionType_TurnLightsOn,
	AIActionType_TurnLightsOff,
	AIActionType_COUNT
};
String AIActionType_ToString(AIActionType type);

struct AIAction
{
	AIActionType Type;
	
	EntityHandle Target;

	union
	{
		struct
		{
			f32 Duration;
		} Idle;
	};

	String Key;
	String Description;
	String UnavailabilityReason;
};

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

union AIActionTransientState
{
	struct
	{
		f32 EnterTime;
	} Idle;
};

#define AI_PLAN_MAX_ACTION_COUNT 24
struct AIPlan
{
	AIAction Actions[AI_PLAN_MAX_ACTION_COUNT];
	u32 ActionCount;
	
	struct
	{
		u16 Index;
		u16 State;
		AIActionTransientState Transient;
	} CurrentAction;
};

enum AI_TickPlanResult
{
	AI_TickPlanResult_NoStrategy,
	AI_TickPlanResult_NoPlan,
	AI_TickPlanResult_Continue,
	AI_TickPlanResult_FinishedPlan,
	AI_TickPlanResult_FailedAction,
};

AI_TickPlanResult AI_TickPlan(EntityHandle entityHandle, String* outFailureReason);