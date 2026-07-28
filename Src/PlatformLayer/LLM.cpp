#include "LLM.h"
#include "Platform.h"
#include <llama.h>
#include <SDL3/SDL_log.h>

extern GameMemory g_GameMemory;

void LLM_Test()
{
	printf("llama_ftype_name: %s\n", llama_ftype_name(LLAMA_FTYPE_MOSTLY_Q4_0));
}

LLM LLM_LoadModel(LLMParams llmParams, String modelPath)
{
	LLM llm = LLM{};
	llm.Params = llmParams;

	// load dynamic backends
	ggml_backend_load_all();

	// initialize the model
	llama_model_params modelParams = llama_model_default_params();
	modelParams.n_gpu_layers = llmParams.NumberOfLayersToOffloadToGPU;

	llm.Model = llama_model_load_from_file(Str_ToCStr(modelPath), modelParams);
	if (llm.Model == nullptr)
	{
		SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load GGUF model.\n");
		return llm;
	}

	LLM_RecreateContextAndSampler(llmParams, &llm);

	return llm;
}

void LLM_RecreateContextAndSampler(LLMParams newParams, LLM* llm)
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

String LLM_ProcessPrompt(LLM* llm, String prompt)
{
	const llama_vocab* vocab = llama_model_get_vocab(llm->Model);

	// tokenize the prompt

	// find the number of tokens in the prompt
	i32 nPrompt = -llama_tokenize(vocab, (char*)prompt.Data, prompt.Size, nullptr, 0, true, true);

	// allocate space for the tokens and tokenize the prompt
	llama_token promptTokens[512];
	if (llama_tokenize(vocab, (char*)prompt.Data, prompt.Size, promptTokens, 512, true, true) < 0)
	{
		SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to tokenize the prompt.\n");
		LLM_FreeModel(llm);
		return String{};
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
			return String{};
		}

		printf(STR_FMT, n, buf);
	}
	printf("\n");

	// prepare a batch for the prompt
	llama_batch batch = llama_batch_get_one(promptTokens, nPrompt);

	if (llama_model_has_encoder(llm->Model))
	{
		if (llama_encode(llm->Context, batch))
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to encode.\n");
			return String{};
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

	String result = String{};
	result.Data = Arena_Marker(g_GameMemory.FrameArena);

	for (i32 nPos = 0; nPos + batch.n_tokens < nPrompt + llm->Params.NumberOfTokensToPredict; )
	{
		// evaluate the current batch with the transformer model
		if (llama_decode(llm->Context, batch))
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to decode.\n");
			return String{};
		}

		nPos += batch.n_tokens;

		// sample the next token
		{
			newTokenId = llama_sampler_sample(llm->Sampler, llm->Context, -1);

			// is it an end of generation?
			if (llama_vocab_is_eog(vocab, newTokenId))
			{
				break;
			}

			char buf[128];
			int n = llama_token_to_piece(vocab, newTokenId, buf, sizeof(buf), 0, true);
			if (n < 0)
			{
				SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to convert token to piece.\n");
				return String{};
			}

			String piece = Str_Copy(Str(buf, n), g_GameMemory.FrameArena);
			result.Size += piece.Size;

			printf(STR_FMT, STR_ARG(piece));
			fflush(stdout);

			// prepare the next batch with the sampled token
			batch = llama_batch_get_one(&newTokenId, 1);

			nDecode += 1;
		}
	}

	printf("\n");

	i64 tMainEnd = ggml_time_us();

	printf("Decoded %d tokens in %.2f s, speed: %.2f t/s\n", nDecode, (tMainEnd - tMainStart) / 1000000.0f, nDecode / ((tMainEnd - tMainStart) / 1000000.0f));

	printf("\n");
	llama_perf_sampler_print(llm->Sampler);
	llama_perf_context_print(llm->Context);
	printf("\n");

	return result;
}

void LLM_FreeModel(LLM* llm)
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

	*llm = LLM{};
}