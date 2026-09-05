#pragma once

#include "Common.h"

#include <llama.h>
#include <SDL3/SDL.h>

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

		struct
		{
			LLMTransaction* Transaction;
		} SubmitTransaction;
	};
};

typedef SDL_AtomicU32 LLMTransactionState;
enum LLMTransactionState_
{
	LLMTransactionState_NotSubmitted = 0,
	LLMTransactionState_Queued		 = 1,
	LLMTransactionState_Generating	 = 2,
	LLMTransactionState_Complete	 = 3,
};

#define LLM_MAX_PROMPT_SIZE_BYTES (KiB(8))
#define LLM_MAX_PROMPT_SIZE_TOKENS (LLM_MAX_PROMPT_SIZE_BYTES/8)

#define LLM_MAX_RESPONSE_SIZE_TOKENS 512
#define LLM_MAX_RESPONSE_SIZE_BYTES (LLM_MAX_RESPONSE_SIZE_TOKENS * 8)

struct LLMTransactionSLL
{
	LLMTransaction* First;
	LLMTransaction* Last;
};

struct LLMTransaction
{
	LLMTransactionState State;

	f32 SubmitTime;
	f32 GenerationStartTime;
	f32 CompletionTime;

	String Prompt;
	String Response;
};

void LLM_Init();
LLMTransaction* LLM_CreateTransaction();
void LLM_EnqueueCommand(LLMCommand command);
void LLM_Dispose();