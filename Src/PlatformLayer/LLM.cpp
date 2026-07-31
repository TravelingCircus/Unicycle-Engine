#include "LLM.h"
#include "Platform.h"
#include <llama.h>
#include <SDL3/SDL_log.h>

extern bool g_IsGameRunning;
extern GameMemory g_GameMemory;

struct LLMCommandNode
{
	LLMCommand Command;
	LLMCommandNode* Next;
};

struct LLMCommandQueue
{
	LLMCommandNode* First;
	LLMCommandNode* Last;
};

static LLMCommandQueue s_CommandQueue;

void LLM_LoadModel(String modelPath, LLMParams llmParams, String systemPrompt, LLM* llm);
void LLM_RecreateContextAndSampler(LLMParams newParams, String systemPrompt, LLM* llm);
void LLM_ProcessPrompt(LLM* llm, String prompt);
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

	Arena_Clear(llm->HistoryArena);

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

static void LLM_ProcessPrompt(LLM* llm, String prompt)
{
#define GEMMA_4_TURN_START "<|turn>"
#define GEMMA_4_TURN_END "<turn|>"
	
	// Format prompt
	String formattedPrompt = Str_Format(g_GameMemory.PermanentArena,
		GEMMA_4_TURN_START "user" "\n"
		"%S" GEMMA_4_TURN_END "\n"
		"\n"
		GEMMA_4_TURN_START "model" "\n",
		prompt);

	// Add System Prompt, if context is fresh
	if (llm->HistoryArena->Allocated == 0)
	{
		formattedPrompt = Str_Format(
			g_GameMemory.PermanentArena,
			GEMMA_4_TURN_START "system" "\n"
			"%S" GEMMA_4_TURN_END "\n"
			"\n"
			"%S",
			llm->SystemPrompt,
			formattedPrompt);
	}

#undef GEMMA_4_TURN_START
#undef GEMMA_4_TURN_END

	const llama_vocab* vocab = llama_model_get_vocab(llm->Model);
	
	// tokenize the prompt
	
	// find the number of tokens in the prompt
	i32 nPrompt = -llama_tokenize(vocab, (char*)formattedPrompt.Data, formattedPrompt.Size, nullptr, 0, true, true);

	// allocate space for the tokens and tokenize the prompt
	llama_token promptTokens[512];
	if (llama_tokenize(vocab, (char*)formattedPrompt.Data, formattedPrompt.Size, promptTokens, 512, true, true) < 0)
	{
		SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to tokenize the prompt.\n");
		LLM_FreeModel(llm);
		return;
	}

	// print the prompt token-by-token
	printf("\n");
	for (i32 i = 0; i < nPrompt; i++)
	{
		llama_token token = promptTokens[i];

		char buf[128];
		int n = llama_token_to_piece(vocab, token, buf, sizeof(buf), 0, true);
		if (n < 0)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to convert token to piece.\n");
			return;
		}

		String piece = Str_Copy(Str(buf, n), llm->HistoryArena);
		printf(STR_FMT, STR_ARG(piece));
	}
	printf("\n");

	// prepare a batch for the prompt
	llama_batch batch = llama_batch_get_one(promptTokens, nPrompt);

	if (llama_model_has_encoder(llm->Model))
	{
		if (llama_encode(llm->Context, batch))
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to encode.\n");
			return;
		}

		llama_token decoderStartTokenId = llama_model_decoder_start_token(llm->Model);
		if (decoderStartTokenId == LLAMA_TOKEN_NULL)
		{
			decoderStartTokenId = llama_vocab_bos(vocab);
		}

		batch = llama_batch_get_one(&decoderStartTokenId, 1);
	}

	// main loop
	i64 tMainStart = ggml_time_us();
	i32 nDecode = 0;
	llama_token newTokenId;

	for (i32 nPos = 0; nPos + batch.n_tokens < nPrompt + llm->Params.NumberOfTokensToPredict; )
	{
		// evaluate the current batch with the transformer model
		if (llama_decode(llm->Context, batch))
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to decode.\n");
			return;
		}

		nPos += batch.n_tokens;

		// sample the next token
		{
			newTokenId = llama_sampler_sample(llm->Sampler, llm->Context, -1);

			char buf[128];
			int n = llama_token_to_piece(vocab, newTokenId, buf, sizeof(buf), 0, true);
			if (n < 0)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to convert token to piece.\n");
				return;
			}

			String piece = Str_Copy(Str(buf, n), llm->HistoryArena);

			printf(STR_FMT, STR_ARG(piece));
			fflush(stdout);

			// is it an end of generation?
			if (llama_vocab_is_eog(vocab, newTokenId))
			{
				break;
			}

			// prepare the next batch with the sampled token
			batch = llama_batch_get_one(&newTokenId, 1);

			nDecode += 1;
		}
	}

	Str_Copy(STR("\n\n"), llm->HistoryArena);
	printf("\n");

	i64 tMainEnd = ggml_time_us();

	printf("Decoded %d tokens in %.2f s, speed: %.2f t/s\n", nDecode, (tMainEnd - tMainStart) / 1000000.0f, nDecode / ((tMainEnd - tMainStart) / 1000000.0f));

	printf("\n");
	llama_perf_sampler_print(llm->Sampler);
	llama_perf_context_print(llm->Context);
	printf("\n");
}

static void LLM_FreeModel(LLM* llm)
{
	if (llm->Sampler)
	{
		llama_sampler_free(llm->Sampler);
	}
	if (llm->Context)
	{
		llama_free(llm->Context);
	}
	if (llm->Model)
	{
		llama_model_free(llm->Model);
	}

	Arena_Clear(llm->HistoryArena);
	Arena* historyArena = llm->HistoryArena;

	*llm = LLM{};
	llm->HistoryArena = historyArena;
}

static i32 LLM_ThreadEntryFunction(void* data)
{
	SDL_Log("Launched LLM Thread Entry Function.");

	LLM* llm = (LLM*)g_GameMemory.LLM;

	while (g_IsGameRunning)
	{
		if (s_CommandQueue.First == nullptr)
		{
			continue;
		}

		// FIXME(yarik): Syncronize between threads
		LLMCommand command = s_CommandQueue.First->Command;
		SLLQueuePop(s_CommandQueue.First, s_CommandQueue.Last);

		switch (command.Type)
		{
			case LLMCommandType_LoadModel:
			{
				LLM_LoadModel(command.LoadModel.ModelPath, command.LoadModel.Params, command.LoadModel.SystemPrompt, llm);
			}
			break;

			case LLMCommandType_RecreateContextAndSampler:
			{
				LLM_RecreateContextAndSampler(command.RecreateContextAndSampler.NewParams, command.RecreateContextAndSampler.SystemPrompt, llm);
			}
			break;

			case LLMCommandType_ProcessPrompt:
			{
				LLM_ProcessPrompt(llm, command.ProcessPrompt.Prompt);
			}
			break;

			case LLMCommandType_ClearContext:
			{
				llama_memory_t memory = llama_get_memory(llm->Context);
				llama_memory_clear(memory, true);
				Arena_Clear(llm->HistoryArena);

				llm->SystemPrompt = command.ClearContext.SystemPrompt;
			}
			break;

			case LLMCommandType_FreeModel:
			{
				LLM_FreeModel(llm);
			}
			break;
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

void LLM_Init()
{
	LLM* llm = ALLOC(g_GameMemory.PermanentArena, LLM, 1);
	*llm = LLM{};
	llm->HistoryArena = Arena_InitAllocator(Wrap(AllocatorType::Arena, g_GameMemory.PermanentArena), KiB(128), AllocatorFlags::None);

	g_GameMemory.LLM = llm;
	g_GameMemory.LLMThread = LLM_LaunchThread();
}

void LLM_EnqueueCommand(LLMCommand command)
{
	LLMCommandNode* node = ALLOC(g_GameMemory.PermanentArena, LLMCommandNode, 1);
	node->Command = command;
	node->Next = 0;

	// FIXME(yarik): Syncronize between threads
	SLLQueuePush(s_CommandQueue.First, s_CommandQueue.Last, node);
}

void LLM_Dispose()
{
	LLM* llm = (LLM*)g_GameMemory.LLM;
	SDL_Thread* llmThread = g_GameMemory.LLMThread;

	SDL_WaitThread(llmThread, nullptr);
}