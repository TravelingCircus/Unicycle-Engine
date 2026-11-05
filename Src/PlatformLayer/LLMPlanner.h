#pragma once
#include "CommonInclude.h"
#include "LLM.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

struct LLMPlanner
{
	Pool* PlanPool;
	Pool* ModelNodePool;
};

void LLMPlanner_Init(GameMemory* gameMemory);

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

enum AIActionType
{
	AIActionType_Invalid,
	AIActionType_Idle,
	AIActionType_Move,
	AIActionType_Interact,
	AIActionType_TakeProp,
	AIActionType_DropProp,
	AIActionType_COUNT
};
String AIActionType_ToString(AIActionType type);

struct AIAction
{
	AIActionType Type;

	union
	{
		struct
		{
			f32 Duration;
		} Idle;

		struct
		{
			EntityHandle Target;
		} Move;

		struct
		{
			EntityHandle Target;
			Variant32 Params[INTERACT_PARAM_COUNT];
		} Interact;

		struct
		{
			EntityHandle Prop;
		} TakeProp;
	};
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

void LLMPlanner_UpdateObservations(EntityHandle agentHandle);
String LLMPlanner_PreparePlanPrompt(EntityHandle entityHandle, String strategy, bool finishedPlan, AIAction* failedAction, String failureReason);
String LLMPlanner_PrepareStrategyPrompt(EntityHandle entityHandle, String goal);

struct LLMPlanner_ParsingResult
{
	String Progress;
	AIPlan* Plan;
};

LLMPlanner_ParsingResult LLMPlanner_ParseResponse(String response);

LLMConversation* LLMPlanner_StartDevisingNextAction(EntityHandle entityHandle);
// NOTE(yarik): Devised plan is set to Entity's Plan
LLMConversation* LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction = nullptr, String failureReason = String{});
LLMConversation* LLMPlanner_StartDevisingStrategyFor(EntityHandle entityHandle);

enum AI_TickPlanResult
{
	AI_TickPlanResult_NoStrategy,
	AI_TickPlanResult_NoPlan,
	AI_TickPlanResult_FailedPrecondition,
	AI_TickPlanResult_FailedAction,
	AI_TickPlanResult_Continue,
	AI_TickPlanResult_FinishedPlan,
};

AI_TickPlanResult AI_TickPlan(EntityHandle entityHandle, String* failureReason);

void AI_Update();