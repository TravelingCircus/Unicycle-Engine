#include "LLM.h"

#include <Utils.h>

#include <llama.h>
#include <llguidance_c.h>

extern bool g_IsGameRunning;
extern GameMemory g_GameMemory;

static i32 LLM_ThreadMain(void* llmPtr);

static const char* s_Grammar = R"LARK(
start: recap "\n\n" plan "\n\n" action_list

recap: "Recap: " text
plan: "Plan: " text

action_list: "Action List:\n" action{1,10}

action: "Action:\n" action_body

action_body: move_action | idle_action | interact_action | take_prop_action | drop_prop_action

move_action: "Type: GoTo\n" "Target: [" INTEGER "]\n"
idle_action: "Type: Idle\n" "Duration: " FLOAT "\n"
interact_action: "Type: Interact\n" "Target: [" INTEGER "]\n"
take_prop_action: "Type: TakeProp\n" "Prop: [" INTEGER "]\n"
drop_prop_action: "Type: DropProp\n"

vector: "(" FLOAT ", " FLOAT ")"
 
reasoning_text: reasoning_line ("\n" reasoning_line)*
reasoning_line: /(?!<channel\|>)[^\n]+/

text: /[^\n]+/

FLOAT: /-?[0-9]{1,3}\.[0-9]{2}/
INTEGER: /[0-9]{1,8}/
)LARK";

String LLMConversationState_ToString(u32 value)
{
	switch (value)
	{
#define X(name, value) case LLMConversationState_##name: return STR(#name);
		LLMConversationState_VALUES()
#undef X

	default:
		return STR("Missing ToString case!");
	}
}

void LLM_Init()
{
	LLM* llm = ALLOC(g_GameMemory.PermanentArena, LLM, 1);
	g_GameMemory.LLM = llm;
	*llm = LLM{};

	Allocator backingAllocator = Wrap(AllocatorType_Arena, g_GameMemory.PermanentArena);
	llm->ConversationPool = Pool_InitAllocator(backingAllocator, sizeof(LLMConversationAllocation), 128);
	llm->StagePool = Pool_InitAllocator(backingAllocator, sizeof(LLMStageAllocation), 256);

	llm->Params.ModelPath = g_GameMemory.Config.LLMPath;
	llm->Params.TotalKVCacheTokens = 1024 * 8;
	llm->Params.LayersToOffloadToGPU = 999;
	llm->Params.SequenceCount = 4;
	llm->Params.MaxBatchSize = 512;

	llm->Sequences = ALLOC(g_GameMemory.PermanentArena, LLMSequence, llm->Params.SequenceCount);
	MemoryZero(llm->Sequences, sizeof(LLMSequence) * llm->Params.SequenceCount);

	g_GameMemory.LLMThread = SDL_CreateThread(LLM_ThreadMain, "LLM Thread", llm);
}

void LLM_Dispose()
{
	LLM* llm = (LLM*)g_GameMemory.LLM;
	SDL_Thread* llmThread = g_GameMemory.LLMThread;

	SDL_WaitThread(llmThread, nullptr);
}

static i32 LLM_ThreadMain(void* llmPtr)
{
	SDL_Log("Launched LLM Thread");

	LLM* llm = (LLM*)llmPtr;

#pragma region Init

	// LoadModel
	{
		ggml_backend_load_all();

		llama_model_params modelParams = llama_model_default_params();
		modelParams.n_gpu_layers = llm->Params.LayersToOffloadToGPU;

		llm->Model = llama_model_load_from_file(Str_ToCStr(llm->Params.ModelPath), modelParams);

		if (llm->Model == nullptr)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GGUF model.\n");
			return 1;
		}

		llm->Vocab = llama_model_get_vocab(llm->Model);
	}

	// Create Context
	{
		llama_context_params contextParams = llama_context_default_params();
		contextParams.n_ctx = llm->Params.TotalKVCacheTokens;
		contextParams.n_batch = llm->Params.MaxBatchSize;
		contextParams.n_seq_max = llm->Params.SequenceCount + 1;
		contextParams.kv_unified = true;

		llm->Context = llama_init_from_model(llm->Model, contextParams);
		if (llm->Context == nullptr)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to create the llama_context.\n");
			return 1;
		}
	}

#pragma endregion

#pragma region Main Loop

//-----------------------------------------------------------------------------------
#define ABORT_STAGE(sequencePtr, errorState, errorMessage)							\
																					\
if (errorMessage != nullptr) SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, errorMessage);		\
																					\
RESET_SEQUENCE(sequencePtr)															\
																					\
SDL_LockSpinlock(&sequencePtr->Conversation->Lock);									\
sequencePtr->Conversation->CurrentStage->State = errorState;						\
SDL_UnlockSpinlock(&sequencePtr->Conversation->Lock);								
//-----------------------------------------------------------------------------------

//---------------------------------------------------
#define RESET_SEQUENCE(sequencePtr)					\
													\
llama_sampler_free(sequencePtr->DefaultSampler);	\
llama_sampler_free(sequencePtr->GrammarSampler);	\
													\
sequencePtr->DefaultSampler = nullptr;				\
sequencePtr->GrammarSampler = nullptr;				\
sequencePtr->State = LLMSequeceStage_Free;			
//---------------------------------------------------

	u32 batchSize = llm->Params.MaxBatchSize;
	llama_batch batch = llama_batch_init(batchSize, 0, 1);

	while (g_IsGameRunning && !llm->StopSignaled)
	{
		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			bool startedNewStage = false;

			if (llm->Sequences[s].State == LLMSequeceStage_Free && SDL_GetAtomicPointer((void**)&llm->ConversationQueue.First) != nullptr)
			{
				SDL_LockSpinlock(&llm->ConversationQueue.Lock);

				if (llm->ConversationQueue.First != nullptr)
				{
					MemoryZero(&llm->Sequences[s], offsetof(LLMSequence, ConversationTokens));
				
					llm->Sequences[s].Conversation = llm->ConversationQueue.First->Conversation;
					SLLQueuePop(llm->ConversationQueue.First, llm->ConversationQueue.Last);

					llama_memory_t memory = llama_get_memory(llm->Context);
					llama_memory_seq_rm(memory, (llama_seq_id)s, -1, -1);

					startedNewStage = true;
				}

				SDL_UnlockSpinlock(&llm->ConversationQueue.Lock);
			}
			else if (llm->Sequences[s].State == LLMSequeceStage_Waiting)
			{
				SDL_LockSpinlock(&llm->Sequences[s].Conversation->Lock);

				if (llm->Sequences[s].Conversation->SignalledInteractionEnd)
				{
					LLMStage* stage = llm->Sequences[s].Conversation->FirstStage;
					while (stage != nullptr)
					{
						stage->State = LLMConversationState_CompletedReleased;
						stage = stage->Next;
					}
					RESET_SEQUENCE((&llm->Sequences[s]));
				}
				else if (llm->Sequences[s].Conversation->CurrentStage->Next != nullptr)
				{
					llm->Sequences[s].Conversation->CurrentStage = llm->Sequences[s].Conversation->CurrentStage->Next;
					startedNewStage = true;
				}

				SDL_UnlockSpinlock(&llm->Sequences[s].Conversation->Lock);
			}

			if (!startedNewStage) continue;

			LLMSequence* sequence = &llm->Sequences[s];
			LLMConversation* conversation = sequence->Conversation;
			LLMStage* stage = conversation->CurrentStage;

			// Default Sampler
			{
				llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
				samplerParams.no_perf = true;

				sequence->DefaultSampler = llama_sampler_chain_init(samplerParams);
				llama_sampler_chain_add(sequence->DefaultSampler, llama_sampler_init_temp(0.7f));
				llama_sampler_chain_add(sequence->DefaultSampler, llama_sampler_init_min_p(0.05f, 1));
				llama_sampler_chain_add(sequence->DefaultSampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));
			}

			// Grammar Sampler
			{
				llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
				samplerParams.no_perf = true;

				sequence->GrammarSampler = llama_sampler_chain_init(samplerParams);
				llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_llguidance(llm->Vocab, s_Grammar));
				llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_temp(0.7f));
				llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_min_p(0.05f, 1));
				llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_dist(sequence->Conversation->ID));
			}

			// Tokenize Prompt
			{
				sequence->PromptTokensFirstIndex = sequence->ConversationTokenCount;
				sequence->PromptTokenCount = llama_tokenize(llm->Vocab,
					(char*)stage->Prompt.Data, stage->Prompt.Size,
					&sequence->ConversationTokens[sequence->PromptTokensFirstIndex], LLM_MAX_TOKENS_PER_CONVERSATION - sequence->ConversationTokenCount,
					true, true);
				sequence->PromptTokensProcessed = 0;

				if (sequence->PromptTokenCount < 1)
				{
					const char* message = sequence->PromptTokenCount == 0
						? "Tokenized prompt was 0 tokens long!\n"
						: "Failed to tokenize a prompt.\n";

					ABORT_STAGE(sequence, LLMConversationState_ErrorTokenizeFailed, message);

					continue;
				}

				sequence->ConversationTokenCount += sequence->PromptTokenCount;
			}

			stage->StartTime = (f32)SDL_GetTicksNS() / 1000000000.0f;

			SDL_LockSpinlock(&conversation->Lock);
			stage->State = LLMConversationState_Generating;
			SDL_UnlockSpinlock(&conversation->Lock);

			sequence->State = LLMSequeceStage_Decoding;
		}

		batch.n_tokens = 0;

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];
			
			sequence->LogitIndex = -1;

			switch (sequence->State)
			{
				case LLMSequeceStage_Decoding:
				{
					u32 toBatch = Min(batchSize - batch.n_tokens, sequence->PromptTokenCount - sequence->PromptTokensProcessed);

					for (u32 i = 0; i < toBatch; i++)
					{
						batch.token[batch.n_tokens] = sequence->ConversationTokens[sequence->PromptTokensFirstIndex + sequence->PromptTokensProcessed];

						batch.pos[batch.n_tokens] = sequence->NextPosition;

						batch.n_seq_id[batch.n_tokens] = 1;
						batch.seq_id[batch.n_tokens][0] = s;

						batch.logits[batch.n_tokens] = 0;

						batch.n_tokens++;

						sequence->PromptTokensProcessed++;
						sequence->NextPosition++;
					}

					bool moveToGenerating =
						sequence->PromptTokensProcessed >= sequence->PromptTokenCount
						&& !HAS_FLAGS(sequence->Conversation->CurrentStage->Flags, LLMStageFlags_DecodeOnly);

					if (moveToGenerating)
					{
						sequence->LogitIndex = batch.n_tokens - 1;
						batch.logits[sequence->LogitIndex] = 1;
						sequence->State = LLMSequeceStage_Generating;
					}
				}
				break;

				case LLMSequeceStage_Generating:
				{
					if (batch.n_tokens < batchSize)
					{
						batch.token[batch.n_tokens] = sequence->LastToken;
						batch.pos[batch.n_tokens] = sequence->NextPosition;

						batch.n_seq_id[batch.n_tokens] = 1;
						batch.seq_id[batch.n_tokens][0] = s;

						sequence->LogitIndex = batch.n_tokens;
						batch.logits[sequence->LogitIndex] = 1;

						batch.n_tokens++;
						sequence->NextPosition++;
					}
				}
				break;

				default:
					continue;
			}
		}

		if (batch.n_tokens < 1) continue;

		if (llama_decode(llm->Context, batch) != 0)
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Decode failed! Cancelling affected sequences!\n");

			for (u32 s = 0; s < llm->Params.SequenceCount; s++)
			{
				LLMSequence* sequence = &llm->Sequences[s];

				if (sequence->State == LLMSequeceStage_Decoding || sequence->State == LLMSequeceStage_Generating)
				{
					RESET_SEQUENCE(sequence);
				}
			}

			continue;
		}

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];
			if (sequence->State == LLMSequeceStage_Free || sequence->State == LLMSequeceStage_Waiting) continue;

			LLMConversation* conversation = sequence->Conversation;
			LLMStage* stage = conversation->CurrentStage;

			bool doneGenerating = false;

			if (sequence->State == LLMSequeceStage_Generating && sequence->LogitIndex >= 0)
			{
				if (sequence->ConversationTokenCount >= LLM_MAX_TOKENS_PER_CONVERSATION)
				{
					doneGenerating = true;
				}
				else
				{
					llama_sampler* sampler = (HAS_FLAGS(stage->Flags, LLMStageFlags_Grammar))
						? sequence->GrammarSampler
						: sequence->DefaultSampler;
					sequence->LastToken = llama_sampler_sample(sampler, llm->Context, sequence->LogitIndex);
					sequence->ConversationTokens[sequence->ConversationTokenCount++] = sequence->LastToken;

					SDL_AddAtomicInt(&stage->GeneratedTokenCount, 1);

					doneGenerating =
						llama_vocab_is_eog(llm->Vocab, sequence->LastToken) 
						|| sequence->ConversationTokenCount >= Min(LLM_MAX_TOKENS_PER_CONVERSATION - 1, LLM_MAX_TOKENS_RESPONSE)
						|| SDL_GetAtomicInt(&stage->GeneratedTokenCount) >= LLM_MAX_TOKENS_RESPONSE;
				}
			}
			else if (sequence->State == LLMSequeceStage_Decoding && HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
			{
				doneGenerating = sequence->PromptTokensProcessed >= sequence->PromptTokenCount;
			}

			if (doneGenerating)
			{
				LLMConversation* conversation = sequence->Conversation;
				LLMStage* stage = conversation->CurrentStage;

				stage->Duration = ((f32)SDL_GetTicksNS() / 1000000000.0f) - stage->StartTime;

				// de-tokenize
				if (!HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
				{
					char buffer[128];
					String* fullResponse = &conversation->FullResponse;
					stage->Response.Data = fullResponse->Data + fullResponse->Size;

					for (u32 i = 0; i < stage->GeneratedTokenCount.value && fullResponse->Size < (LLM_MAX_TOKENS_PER_CONVERSATION * LLM_CHARS_PER_TOKEN_HEURISTIC); i++)
					{
						u32 tokenIndex = sequence->PromptTokensFirstIndex + sequence->PromptTokenCount + i;
						i32 n = llama_token_to_piece(llm->Vocab, sequence->ConversationTokens[tokenIndex], buffer, sizeof(buffer), 0, true);

						if (n < 0)
						{
							SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to convert token to piece.\n");
							break;
						}

						u32 pieceSize = Min((u32)n, (LLM_MAX_TOKENS_PER_CONVERSATION * LLM_CHARS_PER_TOKEN_HEURISTIC) - fullResponse->Size);

						MemoryCopy(fullResponse->Data + fullResponse->Size, buffer, pieceSize);
						fullResponse->Size += pieceSize;
						stage->Response.Size += pieceSize;
					}
				}

				bool isLastStage = false;
				{
					SDL_LockSpinlock(&sequence->Conversation->Lock);
					isLastStage = sequence->Conversation->CurrentStage == sequence->Conversation->LastStage;
					SDL_UnlockSpinlock(&sequence->Conversation->Lock);
				}

				LLMStageState exitState{};
				if (!isLastStage || sequence->Conversation->Interactive)
				{
					exitState = LLMConversationState_CompletedAwaiting;
					sequence->State = LLMSequeceStage_Waiting;
				}
				else
				{
					RESET_SEQUENCE(sequence);
					exitState = LLMConversationState_CompletedReleased;
				}

				SDL_LockSpinlock(&sequence->Conversation->Lock);
				sequence->Conversation->CurrentStage->State = exitState;
				SDL_UnlockSpinlock(&sequence->Conversation->Lock);
			}
		}
	}

#undef RESET_SEQUENCE
#undef ABORT_STAGE

#pragma endregion

	llama_batch_free(batch);

	if (llm->Context)
	{
		llama_free(llm->Context);
		llm->Context = nullptr;
	}

	if (llm->Model)
	{
		llama_model_free(llm->Model);
		llm->Model = nullptr;
	}

	return 0;
}

LLMConversation* LLM_Conversation_Create(bool interactive)
{
	LLM* llm = (LLM*)g_GameMemory.LLM;

	LLMConversationAllocation* allocation = (LLMConversationAllocation*)Pool_Alloc(llm->ConversationPool, sizeof(LLMConversationAllocation));
	allocation->Conversation = LLMConversation{};
	allocation->QueueNode = LLMConversationQueueNode{};

	allocation->Conversation.Allocation = allocation;
	allocation->Conversation.FullResponse.Data = (u8*)allocation->ResponseBuffer;

	allocation->Conversation.ID = Random_U64();

	allocation->Conversation.Interactive = interactive;

	allocation->QueueNode.Conversation = &allocation->Conversation;

	return &allocation->Conversation;
}

LLMStage* LLM_Conversation_AppendStage(LLMConversation* conversation, String rawPrompt, LLMRole promptRole, LLMStageFlags flags)
{
	LLM* llm = (LLM*)g_GameMemory.LLM;

	LLMStageAllocation* allocation = (LLMStageAllocation*)Pool_Alloc(llm->StagePool, sizeof(LLMStageAllocation));
	allocation->Stage = LLMStage{};

	LLMStage* stage = &allocation->Stage;
	stage->Allocation = allocation;

	stage->State = LLMConversationState_NotSubmitted;
	stage->ID = Random_U64();

	u32 formattedPromptSize = LLM_FormatPrompt(rawPrompt, 
		g_GameMemory.Config.LLMModelType, 
		promptRole, 
		HAS_FLAGS(flags, LLMStageFlags_Thinking),
		allocation->PromptBuffer, LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC);
	if (formattedPromptSize < 1)
	{
		SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Failed to format the prompt, may be too large!");
		return nullptr;
	}
	stage->Prompt.Data = (u8*)allocation->PromptBuffer;
	stage->Prompt.Size = formattedPromptSize;
	
	stage->Flags = flags;
	stage->PromptRole = promptRole;

	SDL_LockSpinlock(&conversation->Lock);
	if (conversation->LastStage == nullptr)
	{
		conversation->FirstStage = stage;
		conversation->LastStage = stage;
		conversation->CurrentStage = stage;
	}
	else
	{
		conversation->LastStage->Next = stage;
		conversation->LastStage = stage;
	}
	SDL_UnlockSpinlock(&conversation->Lock);

	return stage;
}

void LLM_Conversation_Destroy(LLMConversation* conversation)
{
	SDL_LockSpinlock(&conversation->Lock);

	// Assert able to release
	{
		LLMStage* stage = conversation->FirstStage;
		while (stage != nullptr)
		{
			Assert(stage->State == LLMConversationState_CompletedReleased);
		}
	}

	LLM* llm = (LLM*)g_GameMemory.LLM;

	// Free Stages
	LLMStage* stage = conversation->FirstStage;
	while (stage != nullptr)
	{
		LLMStage* toDelete = stage;
		stage = stage->Next;

		Pool_Free(llm->StagePool, toDelete);
	}

	// Remove from queue and free
	SDL_LockSpinlock(&llm->ConversationQueue.Lock);
	LLMConversationQueueNode* node = llm->ConversationQueue.First;
	while (node != nullptr && node->Next != nullptr)
	{
		if (node->Next->Conversation == conversation)
		{
			node->Next = node->Next->Next;
			Pool_Free(llm->ConversationPool, conversation->Allocation);
			break;
		}
	}

	SDL_UnlockSpinlock(&conversation->Lock);
	
	SDL_UnlockSpinlock(&llm->ConversationQueue.Lock);
}

void LLM_SubmitConversation(LLMConversation* conversation)
{
	LLM* llm = (LLM*)g_GameMemory.LLM;

	SDL_LockSpinlock(&conversation->Lock);
	SDL_LockSpinlock(&llm->ConversationQueue.Lock);

	SLLQueuePush(llm->ConversationQueue.First, llm->ConversationQueue.Last, &conversation->Allocation->QueueNode);
	
	LLMStage* stage = conversation->FirstStage;
	while (stage != nullptr)
	{
		stage->State = LLMConversationState_Queued;
		stage = stage->Next;
	}

	SDL_UnlockSpinlock(&llm->ConversationQueue.Lock);
	SDL_UnlockSpinlock(&conversation->Lock);
}

String LLM_ModelType_ToString(LLM_ModelType value)
{
	switch (value)
	{
#define X(name, value) case LLM_ModelType_##name: return STR(#name);
		LLM_ModelType_VALUES()
#undef X
		default: return STR("Unknown prompt format!");
	}
}

u32 LLM_FormatPrompt(String rawPrompt, LLM_ModelType format, LLMRole role, bool enableThinking, char* buffer, u64 bufferSize)
{
	String systemTurnStart{};
	String userTurnStart{};
	String modelTurnStart{};
	String turnEnd{};

	switch (format)
	{
		case LLM_ModelType_Gemma4:
		{
			systemTurnStart = STR("<|turn>system");
			userTurnStart   = STR("<|turn>user");
			modelTurnStart  = STR("<|turn>model");
			turnEnd			= STR("<turn|>");
		}
		break;

		case LLM_ModelType_QWEN3:
		{
			systemTurnStart = STR("<|im_start|>system");
			userTurnStart   = STR("<|im_start|>user");
			modelTurnStart  = STR("<|im_start|>model");
			turnEnd			= STR("<|im_end|>");
		}
		break;

		default:
			SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Unknown prompt format!");
		case LLM_ModelType_None:
		{
			systemTurnStart = STR("");
			userTurnStart   = STR("");
			modelTurnStart  = STR("");
			turnEnd			= STR("");
		}break;
	}

	String thinking = enableThinking
		? Str_Format(g_GameMemory.FrameArena, "%S\n" "%S\n" "%S\n", systemTurnStart, STR("<|think|>"), turnEnd)
		: STR("");

	String promptTurnStart = role == LLMRole_System
		? systemTurnStart
		: userTurnStart;

	String formatted = Str_Format(g_GameMemory.FrameArena,
		"%S\n" "%S\n" "%S\n" "%S\n" "%S\n",
		thinking,
		promptTurnStart,
		rawPrompt,
		turnEnd,
		modelTurnStart);

	if (formatted.Size > bufferSize) return 0;

	MemoryCopy(buffer, formatted.Data, formatted.Size);
	return formatted.Size;
}