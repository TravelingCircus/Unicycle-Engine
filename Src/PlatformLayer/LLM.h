#pragma once
#include "CommonInclude.h"
#include "DecisionModel.h"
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

#define LLMStageState_VALUES()\
	X(NotSubmitted,		 0) \
	X(Queued,			 1) \
	X(Generating,		 2) \
							\
	X(CompletedBit,		 1024) \
	X(CompletedReleased, 1025) \
	X(CompletedAwaiting, 1026) \
							   \
	X(ErrorBit,				2048) \
	X(ErrorDecodeFailed,	2049) \
	X(ErrorTokenizeFailed,  2050) \
	X(ErrorCancelled,		2051) \

typedef u32 LLMStageState;
enum LLMStageState_
{
#define X(name, value) LLMStageState_##name = value,
	LLMStageState_VALUES()
#undef X
};

String LLMStageState_ToString(u32 value);

#define LLM_MAX_TOKENS_PER_CONVERSATION (1024 * 8)
#define LLM_MAX_TOKENS_PROMPT (1024 * 2)
#define LLM_MAX_TOKENS_RESPONSE (1024 * 4)

#define LLM_CHARS_PER_TOKEN_HEURISTIC 6

typedef u32 LLMRole;
enum LLMRole_
{
	LLMRole_System,
	LLMRole_User,
	LLMRole_Model,
};

struct LLMStageAllocation;

typedef u32 LLMStageFlags;
enum LLMStageFlags_
{
	LLMStageFlags_None				= 0,
	LLMStageFlags_DecodeOnly		= BIT(0),
	LLMStageFlags_DisableThinkingPF	= BIT(1), // NOTE(yarik): Disables thinking **AFTER STAGE HAS BEEN PROCESSED** (PF for post factum).
	LLMStageFlags_Grammar			= BIT(2),
};

// Meta Stages:
// - EnableThinking;
// - AddSystemPrompt;
// - ExtractThinking;
// - DisableThinking;

struct LLMStage
{
	u64 ID;
	String Name;
	LLMStageState State;
	
	LLMStageFlags Flags;
	LLMRole PromptRole;

	DecisionOptionList DecisionOptions;

	String Prompt;
	String Response;
	String CleanResponse;

	f32 StartTime;
	f32 Duration;

	SDL_AtomicInt GeneratedTokenCount;

	LLMStage* Next;
	LLMStageAllocation* Allocation;
};

struct LLMStageAllocation
{
	LLMStage Stage;
	char PromptBuffer[LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC];
};

struct LLMConversationAllocation;

struct LLMConversation
{
	SDL_SpinLock Lock;
	u64 ID;

	bool SignalledInteractionEnd;
	bool EnableThinking;
	bool DecisionMode;
	bool Interactive; // NOTE(nashik): if set to true, will block assigned sequence on completion and wait for further stages to be submitted;

	f32 Temperature;

	struct
	{
		LLMStage* First;
		LLMStage* Last;
		LLMStage* Current;
		u32 Count;
	} Stages;

	String DumbSystemPrompt;
	String SmartSystemPrompt;
	String FullResponse;
	
	LLMConversation* Next;
	LLMConversationAllocation* Allocation;
};

struct LLMConversationQueueNode
{
	LLMConversation* Conversation;
	LLMConversationQueueNode* Next;
};

struct LLMConversationQueue
{
	SDL_SpinLock Lock;
	LLMConversationQueueNode* First;
	LLMConversationQueueNode* Last;
};

struct LLMConversationAllocation
{
	LLMConversation Conversation;
	LLMConversationQueueNode QueueNode;

	char DumbSystemPromptBuffer[LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC];
	char SmartSystemPromptBuffer[LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC];

	// NOTE(yarik): The purpose of '*2' in the end is to make some room for all extracted reasoning and omitted informal plans
	char ResponseBuffer[LLM_MAX_TOKENS_PER_CONVERSATION * LLM_CHARS_PER_TOKEN_HEURISTIC * 2];
};

typedef u32 LLMSequeceState;
enum LLMSequeceState_
{
	LLMSequeceState_Free	   = 0, // waiting for the next conversation
	LLMSequeceState_Decoding   = 1,
	LLMSequeceState_Generating = 2,
	LLMSequeceState_Waiting	   = 3, // waiting for the next stage of an interactive conversation to be submitted
};

struct LLMSequence
{
	LLMSequeceState State;

	LLMConversation* Conversation;
	llama_sampler* DefaultSampler;
	llama_sampler* GrammarSampler;

	llama_batch Batch;
	i32 LogitIndex;
	llama_token LastToken;
	i32 NextPosition;

	Arena* Arena;
	String InternalPrompt;

	// These fields should be last! Do NOT reorder them!
	i32 PromptTokensFirstIndex;
	i32 PromptTokenCount;
	i32 PromptTokensProcessed;

	u32 ConversationTokenCount;
	llama_token ConversationTokens[LLM_MAX_TOKENS_PER_CONVERSATION];
};

struct LLM
{
	b32 StopSignaled;

	SDL_AtomicInt ResetRequested;

	LLMParams Params;
	
	LLMConversationQueue ConversationQueue;
	Pool* DecisionOptionPool;
	Pool* ConversationPool;
	Pool* StagePool;
		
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

u32 LLM_FormatPrompt(String rawPrompt, LLM_ModelType format, LLMRole role, bool enableThinking, bool addTurnStart, char* buffer, u64 bufferSize);

LLMConversation* LLM_Conversation_Create(f32 temperature, bool decisionMode, bool enableThinking, bool interactive);
LLMStage* LLM_Conversation_AppendStage(LLMConversation* conversation, String stageName, String rawPrompt, LLMRole promptRole, LLMStageFlags flags);
LLMStage* LLM_Conversation_AppendStageDecisionChoice(LLMConversation* conversation, String stageName, String state, String question, DecisionOptionList* options);
void LLM_Conversation_Destroy(LLMConversation* conversation);
void LLM_SubmitConversation(LLMConversation* conversation);

void LLM_Dispose();