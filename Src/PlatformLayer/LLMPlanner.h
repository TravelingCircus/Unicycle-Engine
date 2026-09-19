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

enum AIFactType
{
	AIFactType_Room_State,
	AIFactType_Room_Lighting,
	AIFactType_Entity_Position,
	AIFactType_Entity_Emotions,
	AIFactType_Entity_HasProp,
	// ... 
};

struct AIFact
{
	AIFactType Type;
	union
	{
		struct
		{

		} Room_State;
		
		struct
		{

		} Room_Lighting;

		struct
		{
			glm::vec3 Position;
			f32 DistanceThreshold;
		} Entity_Position;

		struct
		{

		} Entity_Emotions;

		struct
		{
			PropType PropType;
		} Entity_HasProp;

		// ...
	};
};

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

	AIFact Preconditions[AI_ACTION_MAX_PRECONDITIONS_COUNT];
	u64 PreconditionCount;

	// TODO(yarik): Add Postconditions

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

	struct
	{

	} Interact;

	struct
	{
		f32 StartTime;
		glm::vec3 StartPosition;
		glm::quat StartRotation;
	} TakeProp;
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

enum MotivationType
{
	MotivationType_StayAlive,
	MotivationType_PerformJob,
	// ...
};

struct Motivation
{
	MotivationType Type;

	u32 Priority;

	union
	{
		struct
		{

		} StayAlive;

		struct
		{

		} PerformJob;

		// ...
	};
};

void LLMPlanner_UpdateObservations(EntityHandle agentHandle);
String LLMPlanner_PreparePlanPrompt(EntityHandle entityHandle, AIAction* failedAction, String failureReason);
String LLMPlanner_PrepareStrategyPrompt(EntityHandle entityHandle, String goal);

struct LLMPlanner_ParsingResult
{
	String PlanSummary;
	AIPlan* Plan;
};

LLMPlanner_ParsingResult LLMPlanner_ParseResponse(String response);

// NOTE(yarik): Devised plan is set to Entity's Plan
void* LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction = nullptr, String failureReason = String{});
void* LLMPlanner_StartDevisingStrategyFor(EntityHandle entityHandle, String goal = {});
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