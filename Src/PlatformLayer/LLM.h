#pragma once
#include "CommonInclude.h"
#include <SDL3/SDL.h>
#include <llama.h>

struct LLMParams
{
	i64 LayersToOffloadToGPU;
	i64 TotalKVCacheTokens;
	i64 SequenceCount;
	i64 MaxBatchSize;
	String ModelPath;
};

#define LLMTransactionState_VALUES()\
	X(NotSubmitted, 0) \
	X(Queued,       1) \
	X(Generating,   2) \
	X(Completed,    3) \
	X(Cancelled,    4) \

typedef SDL_AtomicU32 LLMTransactionState;
enum LLMTransactionState_
{
#define X(name, value) LLMTransactionState_##name = value,
	LLMTransactionState_VALUES()
#undef X
};

String LLMTransactionState_ToString(u32 value);

#define LLM_MAX_SYSTEM_PROMPT_TOKENS 512

#define LLM_MAX_RAW_PROMPT_TOKENS (1024 * 1)
#define LLM_MAX_RAW_PROMPT_BYTES (LLM_MAX_RAW_PROMPT_TOKENS * 8)

#define LLM_MAX_REASONING_TOKENS (1024 * 7)

#define LLM_MAX_RESPONSE_TOKENS (1024 * 8)
#define LLM_MAX_RESPONSE_BYTES (LLM_MAX_RESPONSE_TOKENS * 8)

static_assert(LLM_MAX_REASONING_TOKENS < LLM_MAX_RESPONSE_TOKENS);

struct LLMTransactionAllocation;

struct LLMTransaction
{
	u64 ID;

	LLMTransactionState State;

	f32 SubmitTime;
	f32 GenerationStartTime;
	f32 CompletionTime;
	SDL_AtomicU32 GeneratedTokenCount;

	String Prompt;
	String FullResponse;
	String FormalizedResponse;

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
	char PromptBuffer[LLM_MAX_RAW_PROMPT_BYTES];
	char ResponseBuffer[LLM_MAX_RESPONSE_BYTES];
};

typedef u32 LLMSequeceStage;
enum LLMSequeceStage_
{
	LLMSequeceStage_Idle	    = 0,
	LLMSequeceStage_Decoding1   = 1,
	LLMSequeceStage_Reasoning   = 2,
	LLMSequeceStage_Decoding2   = 3,
	LLMSequeceStage_Formalizing = 4,
};

struct LLMSequence
{
	LLMSequeceStage State;

	LLMTransaction* Transaction;
	llama_sampler* ReasoningSampler;
	llama_sampler* GrammarSampler;
	
	i32 PromptTokensProcessed;
	i32 PromptTokenCount;
	i32 FormalizeTokensProcessed;

	llama_batch Batch;
	i32 LogitIndex;
	llama_token LastToken;
	i32 GeneratedCount;
	u32 ResponseTokenCount;
	u32 FirstFormalizedTokenIndex;
	i32 NextPosition;

	llama_token PromptTokens[LLM_MAX_RAW_PROMPT_TOKENS];
	llama_token ResponseTokens[LLM_MAX_RESPONSE_TOKENS];
};

struct LLM
{
	b32 StopSignaled;

	LLMTransactionQueue TransactionQueue;
	Pool* TransactionPool;

	LLMParams Params;
	
	llama_token* SystemPromptTokens;
	String SystemPrompt;
	i32 SystemPromptTokenCount;
	String FormalizePrompt;
	i32 FormalizePromptTokenCount;

	llama_model* Model;
	llama_context* Context;
	const llama_vocab* Vocab;

	LLMSequence* Sequences;
};

void LLM_Init();

#define LLM_ModelType_VALUES()\
	X(None,   0)	\
	X(Gemma4, 1)	\
	X(QWEN3,  2)

typedef u32 LLM_ModelType;
enum LLM_ModelType_
{
#define X(name, value) LLM_ModelType_##name = value,
	LLM_ModelType_VALUES()
#undef X
	LLM_ModelType_COUNT
};
String LLM_ModelType_ToString(LLM_ModelType value);

String LLM_FormatSystemPrompt(String string, LLM_ModelType format, Arena* arena);
String LLM_FormatPrompt(String string, LLM_ModelType format, bool enableThinking, Arena* arena);

LLMTransaction* LLM_CreateTransaction();
void LLM_DestroyTransaction(LLMTransaction* transaction);
void LLM_SubmitTransaction(LLMTransaction* transaction);

void LLM_Dispose();