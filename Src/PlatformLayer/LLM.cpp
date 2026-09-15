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

//"First of all, check previous recap and actual world model. Understand what have changed since last planning.\n"
//"Produce a short text recap of what has happened so far, what changed and what's current status.\n"

static const char* s_RawSystemPrompt =
"You are an NPC in a 2d top down action game. You will be given the state of the world as seen by you. Entity IDs are given in square braces []. Never refer to entities that weren't mentioned before.\n\n"

"Write a Plan consisting of up to 10 actions.\n"
"The goal of the Plan should be to find Hallway and move all props from Lab1 into Hallway.\n"
"You don't have to achieve the goal within the given number of actions, these are just the next steps. You will later be allowed to continue from where you left off.\n"
"Important: Before adding an action to the list, ask yourself if all preconditions are fulfilled. If no, pick an action to fulfill them and repeat the question.\n"
"You are not allowed to use actions whose preconditions aren't fulfilled!\n"
"Evaluate the given goals critically. After each action, think about how it changes the world state.\n\n"

"Available actions, their preconditions:\n"
"- GoTo (entityID target_entity). Preconditions: the target entity has to be reachable without going through closed doors.\n"
"- Idle (float duration_seconds). Preconditions: none.\n"
"- Interact (entityID interactable). Preconditions: you are standing near the interactable entity.\n"
"- TakeProp (entityID prop). Preconditions: you are standing near the prop, you aren't already holding a prop.\n"
"- DropProp. Preconditions: you are holding a prop.\n\n"

"Additional rules:\n"
"Important: Pay attention to your current room, which is stated in the world model section as first of the rooms!\n\n"
"In order to move a prop, you should take the prop, go to the desired location and then drop the prop. You can only move one prop at a time.\n\n"

"Finally, output the confirmed actions into a neat list."
;

static const char* s_RawFormalizationPrompt =
"Now formalize the planned actions one by one.\n"
;

String LLMTransactionState_ToString(u32 value)
{
	switch (value)
	{
#define X(name, value) case LLMTransactionState_##name: return STR(#name);
		LLMTransactionState_VALUES()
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
	llm->TransactionPool = Pool_InitAllocator(backingAllocator, sizeof(LLMTransactionAllocation), 128);

	llm->Params.ModelPath = g_GameMemory.Config.LLMPath;
	llm->Params.TotalKVCacheTokens = 1024 * 10;
	llm->Params.LayersToOffloadToGPU = 999;
	llm->Params.SequenceCount = 2;
	llm->Params.MaxBatchSize = 1024;

	llm->Sequences = ALLOC(g_GameMemory.PermanentArena, LLMSequence, llm->Params.SequenceCount);
	MemoryZero(llm->Sequences, sizeof(LLMSequence) * llm->Params.SequenceCount);

	llm->SystemPromptTokens = ALLOC(g_GameMemory.PermanentArena, llama_token, LLM_MAX_SYSTEM_PROMPT_TOKENS);
	llm->SystemPrompt = LLM_FormatSystemPrompt(Str_FromCStr(s_RawSystemPrompt), g_GameMemory.Config.LLMModelType, g_GameMemory.PermanentArena);

	llm->FormalizePrompt = LLM_FormatPrompt(Str_FromCStr(s_RawFormalizationPrompt), g_GameMemory.Config.LLMModelType, false, g_GameMemory.PermanentArena);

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

		llm->SystemPromptTokenCount = llama_tokenize(
			llm->Vocab,
			(char*)llm->SystemPrompt.Data,
			llm->SystemPrompt.Size,
			llm->SystemPromptTokens,
			LLM_MAX_SYSTEM_PROMPT_TOKENS,
			true,
			true);

		if (llm->SystemPromptTokenCount < 0)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to tokenize system prompt.\n");
			return 1;
		}

		llama_batch batch = llama_batch_init(llm->SystemPromptTokenCount, 0, 1);
		batch.n_tokens = llm->SystemPromptTokenCount;

		for (u32 i = 0; i < llm->SystemPromptTokenCount; i++)
		{
			batch.token[i] = llm->SystemPromptTokens[i];
			batch.pos[i] = i;

			batch.n_seq_id[i] = 1;
			batch.seq_id[i][0] = llm->Params.SequenceCount;

			batch.logits[i] = 0;
		}

		i32 decodeResult = llama_decode(llm->Context, batch);
		llama_batch_free(batch);

		if (decodeResult != 0)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to evaluate system prompt.\n");
			return 1;
		}

		llama_memory_t systemPromptMemory = llama_get_memory(llm->Context);

		for (u32 i = 0; i < contextParams.n_seq_max - 1; i++)
		{
			llama_memory_seq_cp(
				systemPromptMemory,
				contextParams.n_seq_max - 1,
				i,
				-1,
				-1);
		}

		llm->FormalizePromptTokenCount = llama_tokenize(
			llm->Vocab,
			(char*)llm->FormalizePrompt.Data,
			llm->FormalizePrompt.Size,
			llm->SystemPromptTokens + llm->SystemPromptTokenCount,
			LLM_MAX_SYSTEM_PROMPT_TOKENS - llm->SystemPromptTokenCount,
			true,
			true);

		if (llm->FormalizePromptTokenCount < 0)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to tokenize formalize prompt.\n");
			return 1;
		}
	}

#pragma endregion

#pragma region Main Loop

	u32 batchSize = llm->Params.MaxBatchSize;
	llama_batch batch = llama_batch_init(batchSize, 0, 1);

	while (g_IsGameRunning && !llm->StopSignaled)
	{
		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			if (SDL_GetAtomicPointer((void**)&llm->TransactionQueue.First) == nullptr)
				break;

			if (llm->Sequences[s].State != LLMSequeceStage_Idle)
				continue;

			MemoryZero(&llm->Sequences[s], sizeof(LLMSequence));

			LLMSequence* sequence = &llm->Sequences[s];

			bool poppedTransaction = false;

			SDL_LockSpinlock(&llm->TransactionQueue.Lock);

			if (llm->TransactionQueue.First != nullptr)
			{
				sequence->Transaction = llm->TransactionQueue.First->Transaction;
				SLLQueuePop(llm->TransactionQueue.First, llm->TransactionQueue.Last);
				poppedTransaction = true;
			}

			SDL_UnlockSpinlock(&llm->TransactionQueue.Lock);

			if (!poppedTransaction)
				break;

			llama_memory_t memory = llama_get_memory(llm->Context);

			llama_memory_seq_rm(
				memory,
				(llama_seq_id)s,
				llm->SystemPromptTokenCount,
				-1);

			{
				llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
				samplerParams.no_perf = true;

				sequence->ReasoningSampler = llama_sampler_chain_init(samplerParams);

				llama_sampler_chain_add(
					sequence->ReasoningSampler,
					llama_sampler_init_temp(0.7f));

				llama_sampler_chain_add(
					sequence->ReasoningSampler,
					llama_sampler_init_min_p(0.05f, 1));

				llama_sampler_chain_add(
					sequence->ReasoningSampler,
					llama_sampler_init_dist(LLAMA_DEFAULT_SEED));
			}

			{
				llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
				samplerParams.no_perf = true;

				sequence->GrammarSampler = llama_sampler_chain_init(samplerParams);

				llama_sampler_chain_add(
					sequence->GrammarSampler,
					llama_sampler_init_llguidance(llm->Vocab, s_Grammar));

				llama_sampler_chain_add(
					sequence->GrammarSampler,
					llama_sampler_init_temp(0.7f));

				llama_sampler_chain_add(
					sequence->GrammarSampler,
					llama_sampler_init_min_p(0.05f, 1));

				llama_sampler_chain_add(
					sequence->GrammarSampler,
					llama_sampler_init_dist(sequence->Transaction->ID));
			}

			sequence->PromptTokenCount = llama_tokenize(
				llm->Vocab,
				(char*)sequence->Transaction->Prompt.Data,
				sequence->Transaction->Prompt.Size,
				sequence->PromptTokens,
				LLM_MAX_RAW_PROMPT_TOKENS + 64,
				true,
				true);

			if (sequence->PromptTokenCount < 1)
			{
				if (sequence->PromptTokenCount == 0)
				{
					SDL_LogWarn(
						SDL_LOG_CATEGORY_ERROR,
						"Prompt tokenization yielded 0 tokens.\n");
				}
				else
				{
					SDL_LogError(
						SDL_LOG_CATEGORY_ERROR,
						"Failed to tokenize a prompt.\n");
				}

				llama_sampler_free(sequence->ReasoningSampler);
				llama_sampler_free(sequence->GrammarSampler);

				sequence->ReasoningSampler = nullptr;
				sequence->GrammarSampler = nullptr;
				sequence->State = LLMSequeceStage_Idle;

				SDL_SetAtomicU32(
					&sequence->Transaction->State,
					LLMTransactionState_Cancelled);

				continue;
			}

			sequence->NextPosition = llm->SystemPromptTokenCount;

			sequence->Transaction->GenerationStartTime =
				(f32)SDL_GetTicksNS() / 1000000000.0f;

			SDL_SetAtomicU32(
				&sequence->Transaction->State,
				LLMTransactionState_Generating);

			sequence->State = LLMSequeceStage_Decoding1;
		}

		batch.n_tokens = 0;

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];

			sequence->LogitIndex = -1;

			switch (sequence->State)
			{
				case LLMSequeceStage_Decoding1:
				{
					u32 toBatch = Min(batchSize - batch.n_tokens, sequence->PromptTokenCount - sequence->PromptTokensProcessed);

					for (u32 i = 0; i < toBatch; i++)
					{
						batch.token[batch.n_tokens] = sequence->PromptTokens[sequence->PromptTokensProcessed];

						batch.pos[batch.n_tokens] = sequence->NextPosition;

						batch.n_seq_id[batch.n_tokens] = 1;
						batch.seq_id[batch.n_tokens][0] = s;

						batch.logits[batch.n_tokens] = 0;

						batch.n_tokens++;

						sequence->PromptTokensProcessed++;
						sequence->NextPosition++;
					}

					if (sequence->PromptTokensProcessed >= sequence->PromptTokenCount)
					{
						sequence->LogitIndex = batch.n_tokens - 1;
						batch.logits[sequence->LogitIndex] = 1;

						sequence->State = LLMSequeceStage_Reasoning;
					}
				}
				break;

				case LLMSequeceStage_Reasoning:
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

				case LLMSequeceStage_Decoding2:
				{
					u32 toBatch = Min(batchSize - batch.n_tokens, llm->FormalizePromptTokenCount - sequence->FormalizeTokensProcessed);

					for (u32 i = 0; i < toBatch; i++)
					{
						batch.token[batch.n_tokens] = llm->SystemPromptTokens[llm->SystemPromptTokenCount + sequence->FormalizeTokensProcessed];

						batch.pos[batch.n_tokens] = sequence->NextPosition;

						batch.n_seq_id[batch.n_tokens] = 1;
						batch.seq_id[batch.n_tokens][0] = s;

						batch.logits[batch.n_tokens] = 0;

						batch.n_tokens++;

						sequence->FormalizeTokensProcessed++;
						sequence->NextPosition++;
					}

					if (sequence->FormalizeTokensProcessed >= llm->FormalizePromptTokenCount)
					{
						sequence->LogitIndex = batch.n_tokens - 1;
						batch.logits[sequence->LogitIndex] = 1;

						sequence->FirstFormalizedTokenIndex = sequence->ResponseTokenCount;
						sequence->State = LLMSequeceStage_Formalizing;
					}
				}
				break;

				case LLMSequeceStage_Formalizing:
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

				if (sequence->State == LLMSequeceStage_Idle) continue;

				llama_sampler_free(sequence->ReasoningSampler);
				llama_sampler_free(sequence->GrammarSampler);

				sequence->ReasoningSampler = nullptr;
				sequence->GrammarSampler = nullptr;
				sequence->State = LLMSequeceStage_Idle;

				SDL_SetAtomicU32(&sequence->Transaction->State, LLMTransactionState_Cancelled);
			}

			continue;
		}

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];

			if (sequence->LogitIndex < 0 || (sequence->State != LLMSequeceStage_Reasoning && sequence->State != LLMSequeceStage_Formalizing))
			{
				continue;
			}

			llama_sampler* sampler = sequence->State == LLMSequeceStage_Reasoning
				? sequence->ReasoningSampler
				: sequence->GrammarSampler;

			sequence->LastToken = llama_sampler_sample(sampler, llm->Context, sequence->LogitIndex);

			sequence->ResponseTokens[sequence->ResponseTokenCount++] = sequence->LastToken;

			sequence->GeneratedCount++;

			SDL_SetAtomicU32(&sequence->Transaction->GeneratedTokenCount, sequence->GeneratedCount);

			if (sequence->State == LLMSequeceStage_Reasoning)
			{
				bool doneGenerating =
					llama_vocab_is_eog(llm->Vocab, sequence->LastToken) ||
					sequence->GeneratedCount >= LLM_MAX_REASONING_TOKENS;

				if (doneGenerating)
				{
					if (sequence->ResponseTokenCount + llm->FormalizePromptTokenCount > LLM_MAX_RESPONSE_TOKENS)
					{
						SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Response token buffer too small for formalize prompt.\n");

						LLMTransaction* transaction = sequence->Transaction;

						llama_sampler_free(sequence->ReasoningSampler);
						llama_sampler_free(sequence->GrammarSampler);

						sequence->ReasoningSampler = nullptr;
						sequence->GrammarSampler = nullptr;
						sequence->State = LLMSequeceStage_Idle;

						SDL_SetAtomicU32(&transaction->State, LLMTransactionState_Cancelled);

						continue;
					}

					MemoryCopy(
						sequence->ResponseTokens + sequence->ResponseTokenCount,
						llm->SystemPromptTokens + llm->SystemPromptTokenCount,
						llm->FormalizePromptTokenCount * sizeof(llama_token));

					sequence->ResponseTokenCount += llm->FormalizePromptTokenCount;

					sequence->State = LLMSequeceStage_Decoding2;
				}
			}
			else if (sequence->State == LLMSequeceStage_Formalizing)
			{
				bool doneGenerating =
					llama_vocab_is_eog(llm->Vocab, sequence->LastToken) ||
					sequence->GeneratedCount >= LLM_MAX_RESPONSE_TOKENS;

				if (doneGenerating)
				{
					LLMTransaction* transaction = sequence->Transaction;

					transaction->CompletionTime = (f32)SDL_GetTicksNS() / 1000000000.0f;

					// de-tokenize
					{
						char buffer[128];
						String* fullResponse = &transaction->FullResponse;

						u32 formalizedResponseOffset = 0;
						bool foundFormalizedOffset = false;

						for (u32 i = 0; i < sequence->ResponseTokenCount && fullResponse->Size < LLM_MAX_RESPONSE_BYTES; i++)
						{
							if (i == sequence->FirstFormalizedTokenIndex)
							{
								formalizedResponseOffset = fullResponse->Size;
								foundFormalizedOffset = true;
							}

							i32 n = llama_token_to_piece(llm->Vocab, sequence->ResponseTokens[i], buffer, sizeof(buffer), 0, true);

							if (n < 0)
							{
								SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to convert token to piece.\n");
								return 1;
							}

							u32 pieceSize = Min((u32)n, LLM_MAX_RESPONSE_BYTES - fullResponse->Size);

							MemoryCopy(fullResponse->Data + fullResponse->Size, buffer, pieceSize);
							fullResponse->Size += pieceSize;
						}

						if (foundFormalizedOffset)
						{
							transaction->FormalizedResponse.Data = fullResponse->Data + formalizedResponseOffset;

							transaction->FormalizedResponse.Size = fullResponse->Size - formalizedResponseOffset;
						}
						else
						{
							transaction->FormalizedResponse.Data = fullResponse->Data + fullResponse->Size;
							transaction->FormalizedResponse.Size = 0;
						}
					}

					llama_sampler_free(sequence->ReasoningSampler);
					llama_sampler_free(sequence->GrammarSampler);

					sequence->ReasoningSampler = nullptr;
					sequence->GrammarSampler = nullptr;
					sequence->State = LLMSequeceStage_Idle;

					SDL_SetAtomicU32(&transaction->State, LLMTransactionState_Completed);
				}
			}
		}
	}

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

LLMTransaction* LLM_CreateTransaction()
{
	LLM* llm = (LLM*)g_GameMemory.LLM;

	LLMTransactionAllocation* allocation = (LLMTransactionAllocation*)Pool_Alloc(llm->TransactionPool, sizeof(LLMTransactionAllocation));
	allocation->Transaction = LLMTransaction{};
	allocation->QueueNode = LLMTransactionQueueNode{};

	allocation->Transaction.Allocation = allocation;
	allocation->Transaction.Prompt.Data = (u8*)allocation->PromptBuffer;
	allocation->Transaction.FullResponse.Data = (u8*)allocation->ResponseBuffer;

	allocation->Transaction.ID = Random_U64();

	allocation->QueueNode.Transaction = &allocation->Transaction;

	return &allocation->Transaction;
}

void LLM_DestroyTransaction(LLMTransaction* transaction)
{
	Assert(SDL_GetAtomicU32(&transaction->State) == LLMTransactionState_Completed);
	
	LLM* llm = (LLM*)g_GameMemory.LLM;

	SDL_LockSpinlock(&llm->TransactionQueue.Lock);

	LLMTransactionQueueNode* node = llm->TransactionQueue.First;
	while (node != nullptr && node->Next != nullptr)
	{
		if (node->Next->Transaction == transaction)
		{
			node->Next = node->Next->Next;
			Pool_Free(llm->TransactionPool, transaction->Allocation);
			break;
		}
	}

	SDL_UnlockSpinlock(&llm->TransactionQueue.Lock);
}

void LLM_SubmitTransaction(LLMTransaction* transaction)
{
	Assert(SDL_GetAtomicU32(&transaction->State) == LLMTransactionState_NotSubmitted);

	LLM* llm = (LLM*)g_GameMemory.LLM;

	transaction->SubmitTime = (f32)SDL_GetTicksNS() / 1000000000.0f;

	if (transaction->Prompt.Size < 1)
	{
		SDL_SetAtomicU32(&transaction->State, LLMTransactionState_Cancelled);
		return;
	}

	SDL_LockSpinlock(&llm->TransactionQueue.Lock);

	SLLQueuePush(llm->TransactionQueue.First, llm->TransactionQueue.Last, &transaction->Allocation->QueueNode);
	SDL_SetAtomicU32(&transaction->State, LLMTransactionState_Queued);

	SDL_UnlockSpinlock(&llm->TransactionQueue.Lock);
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

String LLM_FormatSystemPrompt(String rawPrompt, LLM_ModelType format, Arena* arena)
{
	switch (format)
	{
	case LLM_ModelType_Gemma4:
	{
		return Str_Format(arena,
			"<|turn>system\n"
			"%S\n"
			"<turn|>\n",
			rawPrompt);
	}break;

	case LLM_ModelType_QWEN3:
	{
		return Str_Format(arena,
			"<|im_start|>system\n"
			"%S\n"
			"<|im_end|>\n",
			rawPrompt);
	}break;

	default:
		SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Unknown prompt format!");
	case LLM_ModelType_None:
	{
		return Str_Copy(rawPrompt, arena);
	}break;
	}
}

String LLM_FormatPrompt(String rawPrompt, LLM_ModelType format, bool enableThinking, Arena* arena)
{
	switch (format)
	{
	case LLM_ModelType_Gemma4:
	{
		if (enableThinking)
		{
			return Str_Format(arena,
				"<|turn>system\n"
				"<|think|>\n"
				"<turn|>\n"
				"<|turn>user\n"
				"%S\n"
				"<turn|>\n"
				"<|turn>model\n",
				rawPrompt);
		}
		else
		{
			return Str_Format(arena,
				"<|turn>user\n"
				"%S\n"
				"<turn|>\n"
				"<|turn>model\n",
				rawPrompt);
		}
	}
	break;

	case LLM_ModelType_QWEN3:
	{
		return Str_Format(arena,
			"<|im_start|>user\n"
			"%S\n"
			"<|im_end|>\n"
			"<|im_start|>model\n",
			rawPrompt);
	}
	break;

	default:
		SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Unknown prompt format!");
	case LLM_ModelType_None:
	{
		return Str_Copy(rawPrompt, arena);
	}break;
	}
}