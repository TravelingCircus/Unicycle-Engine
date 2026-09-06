#include "LLM.h"
#include <llama.h>

extern bool g_IsGameRunning;
extern GameMemory g_GameMemory;

struct ProcessingData
{
	LLMTransaction* Transaction;
	const llama_vocab* Vocab;
	i32 NPrompt;
	llama_token PromptTokens[LLM_MAX_PROMPT_SIZE_TOKENS];
	llama_token ResponseTokens[LLM_MAX_RESPONSE_SIZE_TOKENS];

	llama_batch Batch;
	i32 NDecode;
	i32 NPosLast;
	llama_token NewTokenId;
};

void LLM_LoadModel(String modelPath, LLMParams llmParams, String systemPrompt, LLM* llm);
void LLM_RecreateContextAndSampler(LLMParams newParams, String systemPrompt, LLM* llm);
void LLM_FreeModel(LLM* llm);

static void LLM_LoadModel(String modelPath, LLMParams llmParams, String systemPrompt, LLM* llm)
{
	Assert(llm->Model == nullptr);
	Assert(llm->Context == nullptr);
	Assert(llm->Sampler == nullptr);

	llm->Params = llmParams;

	// load dynamic backends
	ggml_backend_load_all();

	// initialize the model
	llama_model_params modelParams = llama_model_default_params();
	modelParams.n_gpu_layers = llmParams.NumberOfLayersToOffloadToGPU;

	llm->Model = llama_model_load_from_file(Str_ToCStr(modelPath), modelParams);
	if (llm->Model == nullptr)
	{
		SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GGUF model.\n");
		return;
	}

	LLM_RecreateContextAndSampler(llmParams, systemPrompt, llm);
}

static void LLM_RecreateContextAndSampler(LLMParams newParams, String systemPrompt, LLM* llm)
{
	if (llm->Sampler)
	{
		llama_sampler_free(llm->Sampler);
		llm->Sampler = nullptr;
	}
	if (llm->Context)
	{
		llama_free(llm->Context);
		llm->Context = nullptr;
	}

	llm->SystemPrompt = systemPrompt;

	// initialize the context
	llama_context_params contextParams = llama_context_default_params();
	// n_ctx is the context size
	contextParams.n_ctx = newParams.ContextSize;
	// n_batch is the maximum number of tokens that can be processed in a single call to llama_decode
	contextParams.n_batch = newParams.NumberOfTokensToPredict;
	// enable performance counters
	contextParams.no_perf = false;

	llm->Context = llama_init_from_model(llm->Model, contextParams);
	if (llm->Context == nullptr)
	{
		SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to create the llama_context.\n");
		LLM_FreeModel(llm);
		return;
	}

	// initialize the sampler

	llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
	samplerParams.no_perf = false;
	llm->Sampler = llama_sampler_chain_init(samplerParams);

	llama_sampler_chain_add(llm->Sampler, llama_sampler_init_greedy());
}

//#define GEMMA_4_TURN_START "<|turn>"
//#define GEMMA_4_TURN_END "<turn|>"
//	
//	// Format prompt
//	String formattedPrompt = Str_Format(g_GameMemory.PermanentArena,
//		GEMMA_4_TURN_START "user" "\n"
//		"%S" GEMMA_4_TURN_END "\n"
//		"\n"
//		GEMMA_4_TURN_START "model" "\n",
//		prompt);
//
//	// Add System Prompt, if context is fresh
//	if (llm->HistoryArena->Allocated == 0)
//	{
//		formattedPrompt = Str_Format(
//			g_GameMemory.PermanentArena,
//			GEMMA_4_TURN_START "system" "\n"
//			"%S" GEMMA_4_TURN_END "\n"
//			"\n"
//			"%S",
//			llm->SystemPrompt,
//			formattedPrompt);
//	}
//
//#undef GEMMA_4_TURN_START
//#undef GEMMA_4_TURN_END

static void LLM_FreeModel(LLM* llm)
{
	if (llm->Sampler)
	{
		llama_sampler_free(llm->Sampler);
		llm->Sampler = nullptr;
	}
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
}

static i32 LLM_ThreadEntryFunction(void* data)
{
	SDL_Log("Launched LLM Thread Entry Function.");

	LLM* llm = (LLM*)g_GameMemory.LLM;

	while (g_IsGameRunning)
	{
		// process commands
		while (true)
		{
			LLMCommandNode* commandNode = nullptr;

			// Safely pop a command from the queue
			{
				SDL_LockSpinlock(&llm->CommandQueue.Lock);

				if (llm->CommandQueue.First != nullptr)
				{
					commandNode = llm->CommandQueue.First;
					SLLQueuePop(llm->CommandQueue.First, llm->CommandQueue.Last);
				}

				SDL_UnlockSpinlock(&llm->CommandQueue.Lock);
			}

			if (commandNode == nullptr) break;

			LLMCommand* command = &commandNode->Command;

			switch (command->Type)
			{
			case LLMCommandType_LoadModel:
			{
				LLM_LoadModel(command->LoadModel.ModelPath, command->LoadModel.Params, command->LoadModel.SystemPrompt, llm);
			}
			break;

			case LLMCommandType_RecreateContextAndSampler:
			{
				LLM_RecreateContextAndSampler(command->RecreateContextAndSampler.NewParams, command->RecreateContextAndSampler.SystemPrompt, llm);
			}
			break;

			case LLMCommandType_ClearContext:
			{
				llama_memory_t memory = llama_get_memory(llm->Context);
				llama_memory_clear(memory, true);

				llm->SystemPrompt = command->ClearContext.SystemPrompt;
			}
			break;

			case LLMCommandType_FreeModel:
			{
				LLM_FreeModel(llm);
			}
			break;
			}
		}

		if (!llm->Model || !llm->Context || !llm->Sampler) continue;

		ProcessingData* processingData = (ProcessingData*)llm->Processing;

		// transaction processing start
		if (processingData->Transaction == nullptr)
		{
			if (llm->TransactionQueue.First == nullptr)
			{
				continue;
			}
			else // begin processing
			{
				SDL_LockSpinlock(&llm->TransactionQueue.Lock);
				{
					processingData->Transaction = llm->TransactionQueue.First->Transaction;
					SLLQueuePop(llm->TransactionQueue.First, llm->TransactionQueue.Last);
				}
				SDL_UnlockSpinlock(&llm->TransactionQueue.Lock);

				SDL_SetAtomicU32(&processingData->Transaction->State, LLMTransactionState_Generating);

				processingData->Vocab = llama_model_get_vocab(llm->Model);

				// tokenize the prompt
				{
					String prompt = processingData->Transaction->Prompt;

					processingData->NPrompt = -llama_tokenize(processingData->Vocab, (char*)prompt.Data, prompt.Size, nullptr, 0, true, true);

					i32 bufferSize = sizeof(processingData->PromptTokens) / sizeof(processingData->PromptTokens[0]);
					if (llama_tokenize(processingData->Vocab, (char*)prompt.Data, prompt.Size, processingData->PromptTokens, bufferSize, true, true) < 0)
					{
						SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to tokenize the prompt.\n");
						LLM_FreeModel(llm);
						return 1;
					}
				}

				// prepare a batch for the prompt
				processingData->Batch = llama_batch_get_one(processingData->PromptTokens, processingData->NPrompt);

				if (llama_model_has_encoder(llm->Model))
				{
					if (llama_encode(llm->Context, processingData->Batch))
					{
						SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to encode.\n");
						return 1;
					}

					llama_token decoderStartTokenId = llama_model_decoder_start_token(llm->Model);
					if (decoderStartTokenId == LLAMA_TOKEN_NULL)
					{
						decoderStartTokenId = llama_vocab_bos(processingData->Vocab);
					}

					processingData->Batch = llama_batch_get_one(&decoderStartTokenId, 1);
				}

				processingData->Transaction->GenerationStartTime = (f32)SDL_GetTicksNS() / 1000000000.0;
				processingData->NDecode = 0;
				processingData->NewTokenId = 0;
				processingData->NPosLast = 0;
			}
		}

		// transaction processing main
		bool finishedGenerating = false;
		i32 nPos = processingData->NPosLast;
		while (true)
		{
			// evaluate the current batch with the transformer model
			if (llama_decode(llm->Context, processingData->Batch))
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to decode.\n");
				return 1;
			}
			
			nPos += processingData->Batch.n_tokens;
			processingData->NPosLast = nPos;

			// sample the next token
			{
				processingData->ResponseTokens[processingData->NDecode++] = llama_sampler_sample(llm->Sampler, llm->Context, -1);

				finishedGenerating =
					llama_vocab_is_eog(processingData->Vocab, processingData->NewTokenId)
					|| nPos + processingData->Batch.n_tokens >= processingData->NPrompt + llm->Params.NumberOfTokensToPredict;
				
				// end processing if done generating or yield to process commands
				if (finishedGenerating || llm->CommandQueue.First != nullptr)
				{
					break;
				}

				// prepare the next batch with the sampled token
				processingData->Batch = llama_batch_get_one(&processingData->NewTokenId, 1);
			}
		}

		// transaction processing end
		if (finishedGenerating)
		{
			LLMTransaction* transaction = processingData->Transaction;
			transaction->CompletionTime = (f32)SDL_GetTicksNS() / 1000000000.0;

			char buffer[128];
			for (u32 i = 0; i < processingData->NDecode; i++)
			{
				i32 n = llama_token_to_piece(processingData->Vocab, processingData->NewTokenId, buffer, sizeof(buffer), 0, true);
				if (n < 0)
				{
					SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to convert token to piece.\n");
					return 1;
				}

				String response = processingData->Transaction->Response;
				u32 pieceSize = Min(n, LLM_MAX_RESPONSE_SIZE_BYTES - response.Size);
				MemoryCopy(response.Data + response.Size, buffer, pieceSize);
				response.Size += pieceSize;
			}

			SDL_SetAtomicU32(&transaction->State, LLMTransactionState_Complete);
			*processingData = ProcessingData{};
		}
	}

	return 0;
}

static SDL_Thread* LLM_LaunchThread()
{
	void* data = nullptr;
	SDL_Thread* llmThread = SDL_CreateThread(LLM_ThreadEntryFunction, "LLM Thread", data);
	return llmThread;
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

	allocation->QueueNode.Transaction = &allocation->Transaction;

	return &allocation->Transaction;
}

void LLM_DestroyTransaction(LLMTransaction* transaction)
{
	Assert(SDL_GetAtomicU32(&transaction->State) == LLMTransactionState_Complete);
	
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

	transaction->SubmitTime = (f32)SDL_GetTicksNS() / 1000000000.0;

	SDL_LockSpinlock(&llm->TransactionQueue.Lock);

	SLLQueuePush(llm->TransactionQueue.First, llm->TransactionQueue.Last, &transaction->Allocation->QueueNode);
	SDL_SetAtomicU32(&transaction->State, LLMTransactionState_Queued);

	SDL_UnlockSpinlock(&llm->TransactionQueue.Lock);
}

void LLM_EnqueueCommand(LLMCommand command)
{
	LLM* llm = (LLM*)g_GameMemory.LLM;
	
	LLMCommandNode* node = ALLOC(g_GameMemory.PermanentArena, LLMCommandNode, 1);
	node->Command = command;
	node->Next = 0;

	SDL_LockSpinlock(&llm->CommandQueue.Lock);

	SLLQueuePush(llm->CommandQueue.First, llm->CommandQueue.Last, node);

	SDL_UnlockSpinlock(&llm->TransactionQueue.Lock);
}

void LLM_Init()
{
	LLM* llm = ALLOC(g_GameMemory.PermanentArena, LLM, 1);
	*llm = LLM{};

	llm->Processing = ALLOC(g_GameMemory.PermanentArena, ProcessingData, 1);

	Allocator backingAllocator = Wrap(AllocatorType_Arena, g_GameMemory.PermanentArena);
	llm->TransactionPool = Pool_InitAllocator(backingAllocator, sizeof(LLMTransactionAllocation), 128);
	llm->CommandPool = Pool_InitAllocator(backingAllocator, sizeof(LLMCommandNode), 32);

	g_GameMemory.LLM = llm;
	g_GameMemory.LLMThread = LLM_LaunchThread();
}

void LLM_Dispose()
{
	LLM* llm = (LLM*)g_GameMemory.LLM;
	SDL_Thread* llmThread = g_GameMemory.LLMThread;

	SDL_WaitThread(llmThread, nullptr);
}