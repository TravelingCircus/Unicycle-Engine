#pragma once
#include "CommonInclude.h"
#include "AI.h"
#include "LLM.h"
#include <glm.hpp>
#include <gtc/quaternion.hpp>

String LLMPlanner_PrepareStrategyPrompt(EntityHandle entityHandle, String goal);
String LLMPlanner_PreparePlanPrompt(EntityHandle entityHandle, String strategy, bool finishedPlan, AIAction* failedAction, String failureReason);

LLMConversation* LLMPlanner_StartDevisingStrategyFor(EntityHandle entityHandle);
// NOTE(yarik): Devised plan is set to Entity's Plan
LLMConversation* LLMPlanner_StartDevisingPlanFor(EntityHandle entityHandle, AIAction* failedAction = nullptr, String failureReason = String{});

struct LLMPlanner_ParsingResult
{
	AIPlan* Plan;
};

LLMPlanner_ParsingResult LLMPlanner_ParseResponse(String response);

String LLMPlanner_SerializeWorldModelForDecisionChoice_JSON(EntityHandle agentHandle, AIActionList* unavailableActions);

struct LLMPlanner_GetAgentActions_Result
{
	AIActionList AvailableActions;
	AIActionList UnavailableActions;
};

LLMPlanner_GetAgentActions_Result LLMPlanner_GetAgentActions(EntityHandle agentHandle);
DecisionOptionList LLMPlanner_GetOptionsFromActions(EntityHandle agentHandle, AIActionList* actionList);

void LLMPlanner_AddActionPlanningStage(LLMConversation* conversation, EntityHandle agentHandle);
void LLMPlanner_AddGoalAssessmentStage(LLMConversation* conversation, EntityHandle agentHandle);
LLMConversation* LLMPlanner_StartDevisingNextAction(EntityHandle agentHandle);