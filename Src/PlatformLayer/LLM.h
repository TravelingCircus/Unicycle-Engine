#pragma once
#include "CommonInclude.h"
#include <SDL3/SDL.h>
#include <llama.h>

struct LLMParams
{
	i64 NumberOfLayersToOffloadToGPU;
	i64 NumberOfTokensToPredict;
	i64 ContextSize;
};

enum LLMCommandType
{
	LLMCommandType_None,
	LLMCommandType_LoadModel,
	LLMCommandType_RecreateContextAndSampler,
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
			String SystemPrompt;
		} ClearContext;
	};
};

struct LLMCommandNode
{
	LLMCommand Command;
	LLMCommandNode* Next;
};

struct LLMCommandQueue
{
	SDL_SpinLock Lock;
	LLMCommandNode* First;
	LLMCommandNode* Last;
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

struct LLMTransactionAllocation;

struct LLMTransaction
{
	LLMTransactionState State;

	f32 SubmitTime;
	f32 GenerationStartTime;
	f32 CompletionTime;

	String Prompt;
	String Response;

	LLMTransaction* Next;

	LLMTransactionAllocation* Allocation;
};

struct LLMTransactionQueueNode
{
	LLMTransaction* Transaction;
	LLMTransactionQueueNode* Next;
};

struct LLMTransactionQueue
{
	SDL_SpinLock Lock;
	LLMTransactionQueueNode* First;
	LLMTransactionQueueNode* Last;
};

struct LLMTransactionAllocation
{
	LLMTransaction Transaction;
	LLMTransactionQueueNode QueueNode;
	char PromptBuffer[LLM_MAX_PROMPT_SIZE_BYTES];
	char ResponseBuffer[LLM_MAX_RESPONSE_SIZE_BYTES];
};

struct LLM
{
	LLMTransactionQueue TransactionQueue;
	LLMCommandQueue CommandQueue;

	Pool* TransactionPool;
	Pool* CommandPool;

	LLMParams Params;
	String SystemPrompt;

	llama_model* Model;
	llama_context* Context;
	llama_sampler* Sampler;

	void* Processing;
};

void LLM_Init();

LLMTransaction* LLM_CreateTransaction();
void LLM_DestroyTransaction(LLMTransaction* transaction);
void LLM_SubmitTransaction(LLMTransaction* transaction);

void LLM_EnqueueCommand(LLMCommand command);

void LLM_Dispose();