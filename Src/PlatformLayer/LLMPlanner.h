#pragma once
#include "CommonInclude.h"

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
			ModelNode* Next;

			ModelNode* Entities;
			ModelNode* RemovedEntities;

			bool Visited;
		} Room;

		struct
		{
			EntityHandle Handle;
			ModelNode* Next;
			ModelNode* Prev;

			ModelNode* Old;

			bool Changed;

			EntityModelData Data;
		} Entity;
	};
};

struct WorldModel
{
	EntityHandle AgentHandle;

	ModelNode* CurrentRoom;
	ModelNode* RoomList;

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

#define AI_ACTION_MAX_PRECONDITIONS_COUNT 4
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
			glm::vec3 TargetPosition;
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

#define AI_PLAN_MAX_ACTION_COUNT 20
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
String LLMPlanner_PreparePlanPrompt(EntityHandle entityHandle, AIAction* failedAction, String failureReason);
String LLMPlanner_PrepareStrategyPrompt(EntityHandle entityHandle, String goal);

struct LLMPlanner_ParsingResult
{
	String Progress;
	AIPlan* Plan;
};

LLMPlanner_ParsingResult LLMPlanner_ParseResponse(String response);

// NOTE(yarik): Devised plan is set to Entity's Plan
void* LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction = nullptr, String failureReason = String{});
void* LLMPlanner_StartDevisingStrategyFor(EntityHandle entityHandle);
bool LLMPlanner_DevisePlanFor_Hardcoded(EntityHandle entityHandle);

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