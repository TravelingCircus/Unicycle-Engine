#pragma once
#include "CommonInclude.h"
#include <SDL3/SDL_time.h>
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
	String SystemPrompt;
	Arena* HistoryArena;

	llama_model* Model;
	llama_context* Context;
	llama_sampler* Sampler;
};

enum LLMMessageType
{
	LLMMessageType_RawPrompt,
	LLMMessageType_FormattedPrompt,
	LLMMessageType_Response,
};

struct LLMMessage
{
	LLMMessageType Type;
	SDL_DateTime Timestamp;
	String Data;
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
			String ModelPath;
			LLMParams Params;
			String SystemPrompt;
		} LoadModel;

		struct
		{
			LLMParams NewParams;
			String SystemPrompt;
		} RecreateContextAndSampler;

		struct
		{
			String Prompt;
		} ProcessPrompt;

		struct
		{
			String SystemPrompt;
		} ClearContext;
	};
};

void LLM_Init();
void LLM_EnqueueCommand(LLMCommand command);
void LLM_Dispose();