#pragma once
#include "CommonInclude.h"
#include "AI.h"
#include <llama.h>

enum DecisionType
{
	DecisionType_Choice,
	DecisionType_Noul,
};

struct DecisionOption
{
	String Label;
	String Key;
	String Description;

	llama_token Token;

	f32 Score;
	f32 Probability;
	
	AIAction AIAction;

	DecisionOption* Next;

	u8 StringData[256];
};

struct DecisionOptionList
{
	DecisionOption* First;
	DecisionOption* Last;
	u32 Count;

	// TODO(yarik): Bad place for this. Move somewhere
	DecisionType DecisionType;
	f32 Confidence;
};

DecisionOption* Desicion_AddOption(DecisionOptionList* list, String label, String key, String description, AIAction* action);
String Desicion_FormatPrompt(Arena* arena, String state, String question, DecisionOptionList* options);
AIPlan* Desicion_ProcessChoiceResults(EntityHandle agentHandle, DecisionOptionList* options);