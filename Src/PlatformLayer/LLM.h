#pragma once

#include "Common.h"
#include <llama.h>

struct LLMParams
{
	i64 NumberOfLayersToOffloadToGPU;
	i64 NumberOfTokensToPredict;
	i64 ContextSize;
};

struct LLM
{
	LLMParams Params;

	llama_model* Model;
	llama_context* Context;
	llama_sampler* Sampler;
	
	Arena* HistoryArena;
};

enum LLMCommandType
{
	LLMCommandType_None,
	LLMCommandType_LoadModel,
	LLMCommandType_RecreateContextAndSampler,
	LLMCommandType_ProcessPrompt,
	LLMCommandType_ClearContext,
	LLMCommandType_FreeModel,
	LLMCommandType_COUNT
};

struct LLMCommand
{
	LLMCommandType Type;
	union
	{
		struct
		{
			LLMParams Params;
			String ModelPath;
		} LoadModel;

		struct
		{
			LLMParams NewParams;
		} RecreateContextAndSampler;

		struct
		{
			String Prompt;
		} ProcessPrompt;
	};
};

void LLM_Init();
void LLM_EnqueueCommand(LLMCommand command);
void LLM_Dispose();