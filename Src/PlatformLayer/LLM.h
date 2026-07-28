#pragma once

#include "Common.h"
#include <llama.h>

struct LLMParams
{
	i64 NumberOfLayersToOffloadToGPU;
	i64 NumberOfTokensToPredict;
	i64 ContextSize;
};

struct LLM
{
	LLMParams Params;
	llama_model* Model;
	llama_context* Context;
	llama_sampler* Sampler;
};

void LLM_Test();

LLM LLM_LoadModel(LLMParams params, String modelPath);
void LLM_RecreateContextAndSampler(LLMParams newParams, LLM* llm);
String LLM_ProcessPrompt(LLM* llm, String prompt);
void LLM_FreeModel(LLM* llm);