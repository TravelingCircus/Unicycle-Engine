#include "LLM.h"

#include <Utils.h>

#include <llama.h>
#include <llguidance_c.h>

extern bool g_IsGameRunning;
extern GameMemory g_GameMemory;

static i32 LLM_ThreadMain(void* llmPtr);

//actions: action action action_tail
//action_tail: | action | action action | action action action
static const char* s_Grammar = R"LARK(
start: thinking "\n\n" recap "\n\n" plan "\n\n" action_list

thinking: "<|channel>thought\n" reasoning_text "\n<channel|>"

recap: "Recap: " text
plan: "Plan: " text

action_list: "Action List:\n" action{1,8}

action: "Action:\n" action_body

action_body: move_action | idle_action | interact_action | take_prop_action | drop_prop_action

move_action: "Type: Move\n" "TargetPosition: " vector "\n"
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

static const char* s_RawSystemPrompt =
"<|turn>" "system" "\n"
"You are an NPC in a game. You will be given the state of the world as seen by you. Entity IDs are given in square braces []. Never refer to entities that weren't mentioned before. \n"
"First of all, check previous recap and actual world model. Understand what have changed since last planning.\n"
"Produce a short text recap of what has happened so far, what changed and what's current status.\n"
"DO NOT JUST COPY PREVIOUS RECAP! Produce new recap based on the actual information you've got. Also pay attention to your current room, which is stated in the world model section as first of the rooms!\n"
"Then write a Plan consisting of a list of actions.\n"
"The goal of the Plan should be to find Hallway and move all props from Lab1 into Hallway. You can hold only one prop at a time, and in order to pick it up, you first should approach it.\n"
"When you interact with a door, you only open or close it. You don't automatically enter connected room. Keep this in mind.\n"
"Pay attention to an entity Type, because props only have type 'Prop'. You can ONLY drop a prop, if you are holding it!\n"
"There should be multiple actions to not require replanning for some time, but not more than 8 in total.\n"
"The actions available to you are Move (vec2 position), Idle (float duration_seconds), Interact (entityID interactable), TakeProp (entityID prop), DropProp (prop, that you are holding).\n"
"Finally, format every action from the plan you've made into an Action List in a formal way that can be parsed by a parser.\n"
"<turn|>" "\n"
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
	llm->Params.TotalKVCacheTokens = 4096 * 4;
	llm->Params.LayersToOffloadToGPU = 999;
	llm->Params.SequenceCount = 4;
	llm->Params.MaxBatchSize = 1024;

	llm->Sequences = ALLOC(g_GameMemory.PermanentArena, LLMSequence, llm->Params.SequenceCount);
	MemoryZero(llm->Sequences, sizeof(LLMSequence) * llm->Params.SequenceCount);

	llm->SystemPromptTokens = ALLOC(g_GameMemory.PermanentArena, llama_token, LLM_MAX_SYSTEM_PROMPT_TOKENS);
	llm->SystemPrompt = LLM_FormatSystemPrompt(Str_FromCStr(s_RawSystemPrompt), g_GameMemory.Config.LLMModelType, g_GameMemory.PermanentArena);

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
		contextParams.n_seq_max = llm->Params.SequenceCount+1;
		contextParams.kv_unified = true;

		llm->Context = llama_init_from_model(llm->Model, contextParams);
		if (llm->Context == nullptr)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to create the llama_context.\n");
			return 1;
		}

		// tokenize system prompt
		llm->SystemPromptTokenCount = llama_tokenize(llm->Vocab, 
			(char*)llm->SystemPrompt.Data, llm->SystemPrompt.Size, 
			llm->SystemPromptTokens, 
			LLM_MAX_SYSTEM_PROMPT_TOKENS, 
			true, true);

		if (llm->SystemPromptTokenCount < 0)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to tokenize system prompt.\n");
			return 1;
		}

		// pre-process system prompt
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

		// adding system prompt to kv cache
		i32 decodeResult = llama_decode(llm->Context, batch);
		llama_batch_free(batch);
		if (decodeResult != 0)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to evaluate system prompt.\n");
			return 1;
		}

		// attaching other sequences to system prompt's kv cells
		llama_memory_t systemPromptMemory = llama_get_memory(llm->Context);
		for (u32 i = 0; i < contextParams.n_seq_max-1; i++)
		{
			llama_memory_seq_cp(systemPromptMemory, contextParams.n_seq_max-1, i, -1, -1);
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
			if (SDL_GetAtomicPointer((void**)&llm->TransactionQueue.First) == nullptr) break; // no enqueued transactions left
			if (llm->Sequences[s].State != LLMSequeceState_Idle) continue; // sequence busy

			llm->Sequences[s] = LLMSequence{};
			LLMSequence* sequence = &llm->Sequences[s];

			// pop next transaction
			bool poppedTransaction = false;
			SDL_LockSpinlock(&llm->TransactionQueue.Lock);
			if (llm->TransactionQueue.First != nullptr)
			{
				sequence->Transaction = llm->TransactionQueue.First->Transaction;
				SLLQueuePop(llm->TransactionQueue.First, llm->TransactionQueue.Last);
				poppedTransaction = true;
			}
			SDL_UnlockSpinlock(&llm->TransactionQueue.Lock);

			if (!poppedTransaction) break;

			// reset sequence KV cache
			llama_memory_t memory = llama_get_memory(llm->Context);
			llama_memory_seq_rm(
				memory,
				(llama_seq_id)s,
				llm->SystemPromptTokenCount,
				-1);

			// init sampler
			llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
			samplerParams.no_perf = false;
			sequence->Sampler = llama_sampler_chain_init(samplerParams);

			llama_sampler_chain_add(sequence->Sampler, llama_sampler_init_llguidance(llm->Vocab, s_Grammar));
			llama_sampler_chain_add(sequence->Sampler, llama_sampler_init_temp(0.7f));
			llama_sampler_chain_add(sequence->Sampler, llama_sampler_init_min_p(0.05f, 1));
			llama_sampler_chain_add(sequence->Sampler, llama_sampler_init_dist(LLAMA_DEFAULT_SEED));

			// tokenize prompt
			sequence->PromptTokenCount = llama_tokenize(llm->Vocab, 
				(char*)sequence->Transaction->Prompt.Data, sequence->Transaction->Prompt.Size, 
				sequence->PromptTokens, LLM_MAX_RAW_PROMPT_TOKENS+64, 
				true, true);
			if (sequence->PromptTokenCount < 1)
			{
				if (sequence->PromptTokenCount == 0)
				{
					SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Prompt tokenization yielded 0 tokens.\n");
				}
				else
				{
					SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to tokenize a prompt.\n");
				}
				
				llama_sampler_free(sequence->Sampler);
				sequence->Sampler = nullptr;
				sequence->State = LLMSequeceState_Idle;

				SDL_SetAtomicU32(&sequence->Transaction->State, LLMTransactionState_Cancelled);
				
				continue;
			}

			sequence->Transaction->GenerationStartTime = (f32)SDL_GetTicksNS() / 1000000000.0f;
			SDL_SetAtomicU32(&sequence->Transaction->State, LLMTransactionState_Generating);

			sequence->State = LLMSequeceState_Decoding;
		}

		batch.n_tokens = 0;

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];
			sequence->LogitIndex = -1;

			switch (sequence->State)
			{
				case LLMSequeceState_Decoding:
				{
					u32 toBatch = Min(batchSize - batch.n_tokens, sequence->PromptTokenCount - sequence->PromptTokenProcessed);
					for (u32 i = 0; i < toBatch; i++)
					{
						batch.token[batch.n_tokens] = sequence->PromptTokens[sequence->PromptTokenProcessed];
						batch.pos[batch.n_tokens] = llm->SystemPromptTokenCount + sequence->PromptTokenProcessed;

						batch.n_seq_id[batch.n_tokens] = 1;
						batch.seq_id[batch.n_tokens][0] = s;

						batch.logits[batch.n_tokens] = 0;

						batch.n_tokens++;
						sequence->PromptTokenProcessed++;
					}
					if (sequence->PromptTokenProcessed >= sequence->PromptTokenCount)
					{
						sequence->LogitIndex = batch.n_tokens - 1;
						batch.logits[sequence->LogitIndex] = 1;
						sequence->State = LLMSequeceState_Generating;
						sequence->NextPosition = llm->SystemPromptTokenCount + sequence->PromptTokenCount;
					}
				} break;

				case LLMSequeceState_Generating:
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
				} break;

				default:
					continue;
			}
		}

		if (batch.n_tokens < 1) continue;

		// process the common batch
		if (llama_decode(llm->Context, batch) != 0)
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Decode failed! Cancelling affected sequences! \n");
			for (u32 s = 0; s < llm->Params.SequenceCount; s++)
			{
				LLMSequence* sequence = &llm->Sequences[s];
				if (sequence->State == LLMSequeceState_Idle) continue;

				llama_sampler_free(sequence->Sampler);
				sequence->Sampler = nullptr;
				sequence->State = LLMSequeceState_Idle;

				SDL_SetAtomicU32(&sequence->Transaction->State, LLMTransactionState_Cancelled);
			}
		}

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];
			if (sequence->State != LLMSequeceState_Generating || sequence->LogitIndex < 0) continue;

			// sample generating sequences
			sequence->LastToken = llama_sampler_sample(sequence->Sampler, llm->Context, sequence->LogitIndex);
			sequence->ResponseTokens[sequence->GeneratedCount] = sequence->LastToken;
			sequence->GeneratedCount++;

			SDL_SetAtomicU32(&sequence->Transaction->GeneratedTokenCount, sequence->GeneratedCount);

			// decommision completed transactions
			bool doneGenerating = 
				llama_vocab_is_eog(llm->Vocab, sequence->LastToken)
				|| sequence->GeneratedCount >= LLM_MAX_RESPONSE_TOKENS;

			if (doneGenerating)
			{
				LLMTransaction* transaction = sequence->Transaction;
				transaction->CompletionTime = (f32)SDL_GetTicksNS() / 1000000000.0f;

				// detokenize response
				char buffer[128];
				String* response = &sequence->Transaction->Response;
				for (u32 i = 0; i < sequence->GeneratedCount && response->Size < LLM_MAX_RESPONSE_BYTES; i++)
				{
					i32 n = llama_token_to_piece(llm->Vocab, sequence->ResponseTokens[i], buffer, sizeof(buffer), 0, true);
					if (n < 0)
					{
						SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to convert token to piece.\n");
						return 1;
					}

					u32 pieceSize = Min(n, LLM_MAX_RESPONSE_BYTES - response->Size);
					MemoryCopy(response->Data + response->Size, buffer, pieceSize);
					response->Size += pieceSize;
				}

				llama_sampler_free(sequence->Sampler);
				sequence->Sampler = nullptr;
				sequence->State = LLMSequeceState_Idle;

				SDL_SetAtomicU32(&transaction->State, LLMTransactionState_Completed);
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
	allocation->Transaction.Response.Data = (u8*)allocation->ResponseBuffer;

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

String LLM_FormatPrompt(String rawPrompt, LLM_ModelType format, Arena* arena)
{
	switch (format)
	{
	case LLM_ModelType_Gemma4:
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
	}break;

	case LLM_ModelType_QWEN3:
	{
		return Str_Format(arena,
			"<|im_start|>user\n"
			"%S\n"
			"<|im_end|>\n"
			"<|im_start|>model\n",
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