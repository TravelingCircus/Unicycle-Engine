#pragma once
#include "CommonInclude.h"
#include "AI.h"
#include <llama.h>

enum DecisionType
{
	DecisionType_Choice,
	DecisionType_Noul,
};

struct DecisionChoiceOption
{
	String Label;
	String Key;
	String Description;

	llama_token Token;

	f32 Score;
	f32 Probability;
	
	AIAction AIAction;

	DecisionChoiceOption* Next;

	u8 StringData[256];
};

struct DecisionChoiceOptionList
{
	DecisionChoiceOption* First;
	DecisionChoiceOption* Last;
	DecisionType DecisionType; // TODO(yarik): Bad place for this. Move somewhere
	u32 Count;
};

DecisionChoiceOption* Desicion_Choice_AddOption(DecisionChoiceOptionList* list, String label, String key, String description, AIAction* action);
String Desicion_Choice_FormatPrompt(String state, String question, DecisionChoiceOptionList* options, Arena* arena);
AIPlan* Desicion_Choice_ProcessResults(DecisionChoiceOptionList* options);