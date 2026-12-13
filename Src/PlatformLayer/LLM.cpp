#include "LLM.h"
#include "Assets.h"
#include "Editor.h"

#include <Utils.h>

#include <llama.h>
#include <llguidance_c.h>

extern bool g_IsGameRunning;
extern GameMemory g_GameMemory;
extern String g_FormalizationPrompt;

static i32 LLM_ThreadMain(void* llmPtr);

//start: action_list "\n" progress
static const char* s_Grammar = R"LARK(
start: action_list

action_list: action{1,10}

action: goto | open_door | close_door | turn_on_lights | turn_off_lights | take_prop | drop_prop

goto: "GoTo " "[" INTEGER "]\n"
open_door: "OpenDoor " "[" INTEGER "]\n"
close_door: "CloseDoor " "[" INTEGER "]\n"
turn_on_lights: "TurnOnLights " "[" INTEGER "]\n"
turn_off_lights: "TurnOffLights " "[" INTEGER "]\n"
take_prop: "TakeProp " "[" INTEGER "]\n"
drop_prop: "DropProp\n"

vector: "(" FLOAT ", " FLOAT ")"

text: /[^\n]+/

FLOAT: /-?[0-9]{1,3}\.[0-9]{2}/
INTEGER: /[0-9]{1,8}/
)LARK";

String LLMStageState_ToString(u32 value)
{
	switch (value)
	{
#define X(name, value) case LLMStageState_##name: return STR(#name);
		LLMStageState_VALUES()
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
	llm->DecisionOptionPool = Pool_InitAllocator(backingAllocator, sizeof(DecisionOption), 16384);
	llm->ConversationPool = Pool_InitAllocator(backingAllocator, sizeof(LLMConversationAllocation), 16);
	llm->StagePool = Pool_InitAllocator(backingAllocator, sizeof(LLMStageAllocation), 512);

	llm->Params.ModelPath = g_GameMemory.Config.LLMPath;
	llm->Params.TotalKVCacheTokens = LLM_MAX_TOKENS_PER_CONVERSATION;
	llm->Params.LayersToOffloadToGPU = 999;
	llm->Params.SequenceCount = 2;
	llm->Params.MaxBatchSize = 512;

	llm->Sequences = ALLOC(g_GameMemory.PermanentArena, LLMSequence, llm->Params.SequenceCount);
	MemoryZero(llm->Sequences, sizeof(LLMSequence) * llm->Params.SequenceCount);
	for (u32 i = 0; i < llm->Params.SequenceCount; i++)
	{
		llm->Sequences[i].Arena = Arena_InitAllocator(backingAllocator, LLM_MAX_TOKENS_PER_CONVERSATION * LLM_CHARS_PER_TOKEN_HEURISTIC, AllocatorFlags_None);
	}

	g_GameMemory.LLMThread = SDL_CreateThread(LLM_ThreadMain, "LLM Thread", llm);
}

void LLM_Dispose()
{
	LLM* llm = (LLM*)g_GameMemory.LLM;
	SDL_Thread* llmThread = g_GameMemory.LLMThread;

	SDL_WaitThread(llmThread, nullptr);
}

static llama_token TokenizeSingle(LLM* llm, String label)
{
	llama_token tokens[8] = { 0 };

	i32 tokensCount = llama_tokenize(
		llm->Vocab,
		(char*)label.Data, label.Size,
		tokens, 8,
		false, false);

	if (tokensCount != 1)
	{
		SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Option label must tokenize to exactly one token: " STR_FMT, STR_ARG(label));
		return 0;
	}

	return tokens[0];
}

static i32 LLM_ThreadMain(void* llmPtr)
{
	SDL_Log("Launched LLM Thread");

	LLM* llm = (LLM*)llmPtr;

#pragma region Init

	// Load Model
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
		//contextParams.n_ubatch = llm->Params.MaxBatchSize;
		contextParams.n_seq_max = llm->Params.SequenceCount;
		//contextParams.pooling_type = LLAMA_POOLING_TYPE_LAST;
		//contextParams.attention_type = LLAMA_ATTENTION_TYPE_UNSPECIFIED;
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

//-----------------------------------------------------------------------
#define RESET_SEQUENCE(sequenceIndex)									\
{																		\
	LLMSequence* sequencePtr = &llm->Sequences[sequenceIndex];			\
																		\
	if (sequencePtr->DefaultSampler)									\
		llama_sampler_free(sequencePtr->DefaultSampler); 				\
	if (sequencePtr->GrammarSampler)									\
		llama_sampler_free(sequencePtr->GrammarSampler); 				\
																		\
	llama_memory_t memory = llama_get_memory(llm->Context);				\
	llama_memory_seq_rm(memory, (llama_seq_id)sequenceIndex, -1, -1);	\
																		\
	sequencePtr->DefaultSampler = nullptr;								\
	sequencePtr->GrammarSampler = nullptr;								\
	sequencePtr->State = LLMSequeceState_Free;							\
	sequencePtr->InternalPrompt = String{};								\
	Arena_Clear(sequencePtr->Arena);									\
}
//-------------------------------------------------------------------

//-----------------------------------------------------------------------------------
#define ABORT_STAGE(sequenceIndex, errorState, errorMessage)				\
																			\
if (errorMessage.Size > 0)													\
	SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, STR_FMT, STR_ARG(errorMessage));	\
																			\
RESET_SEQUENCE(sequenceIndex)												\
																			\
LLMSequence* sequencePtr = &llm->Sequences[sequenceIndex];					\
SDL_LockSpinlock(&sequencePtr->Conversation->Lock);							\
sequencePtr->Conversation->Stages.Current->State = errorState;				\
SDL_UnlockSpinlock(&sequencePtr->Conversation->Lock);
//-----------------------------------------------------------------------------------

	u32 batchSize = llm->Params.MaxBatchSize;
	llama_batch batch = llama_batch_init(batchSize, 0, 1);

	while (g_IsGameRunning && !llm->StopSignaled)
	{
		if (SDL_GetAtomicInt(&llm->ResetRequested) == 1)
		{
			SDL_LockSpinlock(&llm->ConversationQueue.Lock);
			{
				llm->ConversationQueue.First = nullptr;
				llm->ConversationQueue.Last = nullptr;
			}
			SDL_UnlockSpinlock(&llm->ConversationQueue.Lock);

			for EachIndex(s, llm->Params.SequenceCount)
			{
				RESET_SEQUENCE(s);
			}

			Pool_Clear(llm->DecisionOptionPool);
			Pool_Clear(llm->ConversationPool);
			Pool_Clear(llm->StagePool);

			SDL_SetAtomicInt(&llm->ResetRequested, 0);

			continue;
		}

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];
			
			bool startedNewStage = false;

			if (sequence->State == LLMSequeceState_Free && SDL_GetAtomicPointer((void**)&llm->ConversationQueue.First) != nullptr)
			{
				SDL_LockSpinlock(&llm->ConversationQueue.Lock);

				if (llm->ConversationQueue.First != nullptr)
				{
					Arena* sequenceArena = sequence->Arena;

					// NOTE(yarik): Omit clearing sequence->ConversationTokens, because it's HUGE
					MemoryZero(sequence, offsetof(LLMSequence, ConversationTokens));

					sequence->Arena = sequenceArena;
					sequence->Conversation = llm->ConversationQueue.First->Conversation;
					SLLQueuePop(llm->ConversationQueue.First, llm->ConversationQueue.Last);

					llama_memory_t memory = llama_get_memory(llm->Context);
					llama_memory_seq_rm(memory, (llama_seq_id)s, -1, -1);

					startedNewStage = true;
				}

				SDL_UnlockSpinlock(&llm->ConversationQueue.Lock);
			}
			else if (sequence->State == LLMSequeceState_Waiting)
			{
				SDL_LockSpinlock(&sequence->Conversation->Lock);

				if (sequence->Conversation->SignalledInteractionEnd)
				{
					LLMStage* stage = sequence->Conversation->Stages.First;
					while (stage != nullptr)
					{
						stage->State = LLMStageState_CompletedReleased;
						stage = stage->Next;
					}
					RESET_SEQUENCE(s);
				}
				else if (sequence->Conversation->Stages.Current->Next != nullptr)
				{
					sequence->Conversation->Stages.Current = sequence->Conversation->Stages.Current->Next;
					startedNewStage = true;
				}

				SDL_UnlockSpinlock(&sequence->Conversation->Lock);
			}

			if (!startedNewStage)
			{
				continue;
			}

			LLMConversation* conversation = sequence->Conversation;
			LLMStage* stage = conversation->Stages.Current;

			// Create Samplers
			if (conversation->DecisionMode || HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
			{
				sequence->DefaultSampler = nullptr;
				sequence->GrammarSampler = nullptr;
			}
			else
			{
				// Default Sampler
				{
					llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
					samplerParams.no_perf = true;

					sequence->DefaultSampler = llama_sampler_chain_init(samplerParams);
					llama_sampler_chain_add(sequence->DefaultSampler, llama_sampler_init_temp(0.7f));
					llama_sampler_chain_add(sequence->DefaultSampler, llama_sampler_init_min_p(0.05f, 1));
					llama_sampler_chain_add(sequence->DefaultSampler, llama_sampler_init_dist(conversation->ID));
				}

				// Grammar Sampler
				{
					llama_sampler_chain_params samplerParams = llama_sampler_chain_default_params();
					samplerParams.no_perf = true;

					sequence->GrammarSampler = llama_sampler_chain_init(samplerParams);
					llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_llguidance(llm->Vocab, s_Grammar));
					llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_temp(0.7f));
					llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_min_p(0.05f, 1));
					llama_sampler_chain_add(sequence->GrammarSampler, llama_sampler_init_dist(conversation->ID));
				}
			}

			sequence->PromptTokenCount = 0;
			sequence->PromptTokensFirstIndex = sequence->ConversationTokenCount;

			// Tokenize Internal Prompt
			if (sequence->InternalPrompt.Size > 0)
			{
				u32 promptTokenCount = llama_tokenize(llm->Vocab,
					(char*)sequence->InternalPrompt.Data, sequence->InternalPrompt.Size,
					&sequence->ConversationTokens[sequence->PromptTokensFirstIndex], LLM_MAX_TOKENS_PER_CONVERSATION - sequence->ConversationTokenCount,
					true, true);

				if (promptTokenCount < 1)
				{
					Arena* temp = sequence->Arena;
					Marker marker = Arena_Marker(temp);

					String message = promptTokenCount == 0
						? STR("Tokenized prompt was 0 tokens long!\n")
						: Str_Format(temp, "Failed to tokenize a prompt. The number of tokens that would have been returned: %u\n", promptTokenCount);

					ABORT_STAGE(s, LLMStageState_ErrorTokenizeFailed, message);

					Arena_Free(temp, marker);

					continue;
				}

				sequence->PromptTokenCount += promptTokenCount;
				sequence->ConversationTokenCount += promptTokenCount;
			}

			// Tokenize Prompt
			{
				u32 promptTokenCount = llama_tokenize(llm->Vocab,
					(char*)stage->Prompt.Data, stage->Prompt.Size,
					&sequence->ConversationTokens[sequence->PromptTokensFirstIndex + sequence->PromptTokenCount], LLM_MAX_TOKENS_PER_CONVERSATION - sequence->ConversationTokenCount,
					true, true);
				sequence->PromptTokensProcessed = 0;

				if (promptTokenCount < 1)
				{
					Arena* temp = sequence->Arena;
					Marker marker = Arena_Marker(temp);

					String message = promptTokenCount == 0
						? STR("Tokenized prompt was 0 tokens long!\n")
						: Str_Format(temp, "Failed to tokenize a prompt. The number of tokens that would have been returned: %u\n", promptTokenCount);

					ABORT_STAGE(s, LLMStageState_ErrorTokenizeFailed, message);

					Arena_Free(temp, marker);

					continue;
				}

				sequence->PromptTokenCount += promptTokenCount;
				sequence->ConversationTokenCount += promptTokenCount;
			}

			// Tokenize Decision Options
			if (conversation->DecisionMode)
			{
				DecisionOption* option = stage->DecisionOptions.First;
				while (option != nullptr)
				{
					option->Token = TokenizeSingle(llm, option->Label);
					option = option->Next;
				}
			}

			stage->StartTime = (f32)SDL_GetTicksNS() / 1000000000.0f;

			SDL_LockSpinlock(&conversation->Lock);
			stage->State = LLMStageState_Generating;
			SDL_UnlockSpinlock(&conversation->Lock);

			sequence->State = LLMSequeceState_Decoding;
			sequence->InternalPrompt = String{};
			Arena_Clear(sequence->Arena);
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

					printf(
						"causal=%d pooling=%d n_ctx=%u n_batch=%u n_ubatch=%u\n",
						llama_get_causal_attn(llm->Context),
						static_cast<int>(llama_pooling_type(llm->Context)),
						llama_n_ctx(llm->Context),
						llama_n_batch(llm->Context),
						llama_n_ubatch(llm->Context)
					);

					printf(
						"prompt_tokens=%d batch_tokens=%d logit_index=%d\n",
						sequence->PromptTokenCount,
						batch.n_tokens,
						sequence->LogitIndex
					);

					bool moveToGenerating =
						sequence->PromptTokensProcessed >= sequence->PromptTokenCount
						&& !HAS_FLAGS(sequence->Conversation->Stages.Current->Flags, LLMStageFlags_DecodeOnly);

					if (moveToGenerating)
					{
						sequence->LogitIndex = batch.n_tokens - 1;
						batch.logits[sequence->LogitIndex] = 1;
						sequence->State = LLMSequeceState_Generating;
					}
				}
				break;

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
				}
				break;

				default:
					continue;
			}
		}

		if (batch.n_tokens < 1) continue;

		// Process(Decode) all tokens in the batch
		if (llama_decode(llm->Context, batch) != 0)
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Decode failed! Cancelling affected sequences!\n");

			for (u32 s = 0; s < llm->Params.SequenceCount; s++)
			{
				LLMSequence* sequence = &llm->Sequences[s];

				if (sequence->State == LLMSequeceState_Decoding || sequence->State == LLMSequeceState_Generating)
				{
					ABORT_STAGE(s, LLMStageState_ErrorDecodeFailed, String{});
				}
			}

			continue;	
		}

		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];
			if (sequence->State == LLMSequeceState_Free || sequence->State == LLMSequeceState_Waiting) continue;

			LLMConversation* conversation = sequence->Conversation;
			LLMStage* stage = conversation->Stages.Current;

			bool doneGenerating = false;

			if (sequence->State == LLMSequeceState_Generating)
			{
				if (conversation->DecisionMode)
				{
					doneGenerating = true;
				}
				else if (sequence->LogitIndex >= 0)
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
							|| sequence->ConversationTokenCount >= LLM_MAX_TOKENS_PER_CONVERSATION
							|| SDL_GetAtomicInt(&stage->GeneratedTokenCount) >= LLM_MAX_TOKENS_RESPONSE;
					}
				}
			}
			else if (sequence->State == LLMSequeceState_Decoding && HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
			{
				doneGenerating = sequence->PromptTokensProcessed >= sequence->PromptTokenCount;
			}

			if (doneGenerating)
			{
				if (conversation->DecisionMode)
				{
					f32* logits = llama_get_logits_ith(llm->Context, sequence->LogitIndex);

					DecisionOptionList* optionList = &stage->DecisionOptions;

					// Collect Option Scores
					for (DecisionOption* option = optionList->First;
						option != nullptr;
						option = option->Next)
					{
						option->Score = logits[option->Token];
					}

					// Stable Softmax With Temperature For Probabilities
					{
						// Calculate Max Score
						f64 maxScore = -((f64)INFINITY);
						{
							for (DecisionOption* option = optionList->First;
								option != nullptr;
								option = option->Next)
							{
								if (option->Score > maxScore)
								{
									maxScore = option->Score;
								}
							}
						}

						// Calculate Unnormalized Probabilities
						f64 sum = 0;
						{
							for (DecisionOption* option = optionList->First;
								option != nullptr;
								option = option->Next)
							{
								option->Probability = exp((option->Score - maxScore) / conversation->Temperature);
								sum += option->Probability;
							}
						}

						// Normalize Probabilities
						{
							for (DecisionOption* option = optionList->First;
								option != nullptr;
								option = option->Next)
							{
								option->Probability = (f32)(option->Probability / sum);
							}
						}
					}

					// Normalized Shannon Entropy For Confidence
					{
						if (optionList->Count < 2)
						{
							optionList->Confidence = 1.0f;
						}
						else
						{
							f64 sum = 0.0f;
							f64 entropy = 0.0f;

							for (DecisionOption* option = optionList->First;
								option != nullptr;
								option = option->Next)
							{
								sum += option->Probability;

								if (option->Probability > 0.0f)
								{
									entropy -= option->Probability * glm::log(option->Probability);
								}
							}

							if (glm::abs(sum - 1.0f) > 1e-6)
							{
								SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Probabilities must sum to 1.0");
							}

							optionList->Confidence = 1.0 - entropy / glm::log(optionList->Count);
							optionList->Confidence = Clamp(0.0f, optionList->Confidence, 1.0f);
						}
					}
				}

				stage->Duration = ((f32)SDL_GetTicksNS() / 1000000000.0f) - stage->StartTime;

				// de-tokenize
				if (!conversation->DecisionMode && !HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
				{
					char buffer[128];
					String* fullResponse = &conversation->FullResponse;
					stage->Response.Data = fullResponse->Data + fullResponse->Size;

					for (u32 i = 0; i < stage->GeneratedTokenCount.value && fullResponse->Size < (LLM_MAX_TOKENS_PER_CONVERSATION * LLM_CHARS_PER_TOKEN_HEURISTIC * 2); i++)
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
					isLastStage = sequence->Conversation->Stages.Current == sequence->Conversation->Stages.Last;
					SDL_UnlockSpinlock(&sequence->Conversation->Lock);
				}

				LLMStageState exitState{};
				if (isLastStage && !sequence->Conversation->Interactive)
				{
					exitState = LLMStageState_CompletedReleased;
					RESET_SEQUENCE(s);
					
					// Save conversation into a file
					Editor* editor = (Editor*)g_GameMemory.Editor;
					if (editor->AIDebugger.SaveConversationsToDisk)
					{
						// Construct path
						String writePath = String{};
						{
							SDL_Time time = 0;
							SDL_GetCurrentTime(&time);
							SDL_DateTime dateTime = SDL_DateTime{};
							SDL_TimeToDateTime(time, &dateTime, true);

							String dataRelativePath = Str_Format(sequence->Arena,
								DATA_DIR_NAME "/" CONVERSATIONS_DIR_NAME "/%i%02i%02i_%02i%02i%02i_%I64u.txt",
								dateTime.year, dateTime.month, dateTime.day,
								dateTime.hour, dateTime.minute, dateTime.second,
								conversation->ID);
							writePath = Path_DataRelativeToDataStyle(dataRelativePath, sequence->Arena);
						}

						// Construct list of prompts and responses
						StringList conversationList = StringList{};
						{
							// Add system prompt
							Str_List_Push(&conversationList,
								conversation->EnableThinking
								? conversation->SmartSystemPrompt
								: conversation->DumbSystemPrompt,
								sequence->Arena);

							LLMStage* pastStage = conversation->Stages.First->PromptRole == LLMRole_System
								? conversation->Stages.First->Next
								: conversation->Stages.First;
							while (pastStage != conversation->Stages.Last)
							{
								if (!HAS_FLAGS(pastStage->Flags, LLMStageFlags_DecodeOnly))
								{
									Str_List_Push(&conversationList, pastStage->Prompt, sequence->Arena);
									Str_List_Push(&conversationList, pastStage->Response, sequence->Arena);
								}

								pastStage = pastStage->Next;
							}

							if (!HAS_FLAGS(pastStage->Flags, LLMStageFlags_DecodeOnly))
							{
								Str_List_Push(&conversationList, conversation->Stages.Last->Prompt, sequence->Arena);
								Str_List_Push(&conversationList, conversation->Stages.Last->Response, sequence->Arena);
							}
						}

						SDL_Log("Saving LLM Conversation %llu into a file: " STR_FMT, conversation->ID, STR_ARG(writePath));
						File_Write(writePath, &conversationList);

						Arena_Clear(sequence->Arena);
					}
				}
				else
				{
					exitState = LLMStageState_CompletedAwaiting;
					sequence->State = LLMSequeceState_Waiting;

					// Clear context if in decision mode
					if (conversation->DecisionMode)
					{
						llama_memory_t memory = llama_get_memory(llm->Context);
						llama_memory_seq_rm(memory, (llama_seq_id)s, -1, -1);

						sequence->ConversationTokenCount = 0;
					}

					if (!HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly) && conversation->EnableThinking)
					{						
						// Extract Clean Response
						String cleanResponse = String{};
						{
							u8* current = stage->Response.Data;
							u8* stringEnd = stage->Response.Data + stage->Response.Size;
							while (current < stringEnd)
							{
								bool skippedReasoning = false;

								// Skip all reasoning
								if (current[0] == '<'
									&& current[1] == '|'
									&& current[2] == 'c')
								{
									while (current < stringEnd)
									{
										if ((current[0] == '|') && (current[1] == '>'))
										{
											skippedReasoning = true;
											current += 2;
											break;
										}

										current++;
									}
								}
								else
								{
									skippedReasoning = true;
								}

								if (skippedReasoning)
								{
									u8* first = current;

									bool foundResponse = false;

									// Skip until END or trailing [<|channel>/<channel|>] tokens
									while (current < stringEnd)
									{
										if (*current == '<')
										{
											foundResponse = true;
											break;
										}

										current++;
									}

									if (foundResponse)
									{
										cleanResponse = Str_Range(first, current);
										break;
									}
								}

								current++;
							}
						}

						if (cleanResponse.Size > 0)
						{
							stage->CleanResponse = cleanResponse;
							
							if (HAS_FLAGS(stage->Flags, LLMStageFlags_DisableThinkingPF))
							{
								conversation->EnableThinking = false;
							}

							llama_memory_t memory = llama_get_memory(llm->Context);
							llama_memory_seq_rm(memory, (llama_seq_id)s, -1, -1);
							
							StringList list = StringList{};

							if (stage->Next != nullptr && HAS_FLAGS(stage->Next->Flags, LLMStageFlags_Grammar))
							{
								Str_List_Push(&list, STR("<|turn>user\n"), sequence->Arena);
								Str_List_Push(&list, cleanResponse, sequence->Arena);
							}
							else
							{
								Str_List_Push(&list,
									conversation->EnableThinking
									? conversation->SmartSystemPrompt
									: conversation->DumbSystemPrompt,
									sequence->Arena);

								LLMStage* pastStage = conversation->Stages.First->PromptRole == LLMRole_System
									? conversation->Stages.First->Next
									: conversation->Stages.First;
								while (pastStage != conversation->Stages.Current)
								{
									if (HAS_FLAGS(pastStage->Flags, LLMStageFlags_DecodeOnly))
									{
										// Skip
									}
									else if (HAS_FLAGS(pastStage->Flags, LLMStageFlags_Grammar))
									{
										Str_List_Push(&list, pastStage->CleanResponse, sequence->Arena);
										Str_List_Push(&list, STR("<turn|>\n"), sequence->Arena);
									}
									else
									{
										Str_List_Push(&list, pastStage->Prompt, sequence->Arena);

										if (!HAS_FLAGS(pastStage->Next->Flags, LLMStageFlags_Grammar))
										{
											Str_List_Push(&list, pastStage->CleanResponse, sequence->Arena);
											Str_List_Push(&list, STR("<turn|>\n"), sequence->Arena);
										}
									}

									pastStage = pastStage->Next;
								}

								if (!HAS_FLAGS(stage->Flags, LLMStageFlags_Grammar))
								{
									Str_List_Push(&list, stage->Prompt, sequence->Arena);
								}
								Str_List_Push(&list, stage->CleanResponse, sequence->Arena);
								Str_List_Push(&list, STR("<turn|>\n"), sequence->Arena);
							}

							StringJoin join = StringJoin{};
							sequence->InternalPrompt = Str_List_Join(&list, &join, sequence->Arena);
							sequence->ConversationTokenCount = 0;
							sequence->NextPosition = 0;
						}
					}
				}

				SDL_LockSpinlock(&sequence->Conversation->Lock);
				sequence->Conversation->Stages.Current->State = exitState;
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

LLMConversation* LLM_Conversation_Create(f32 temperature, bool decisionMode, bool enableThinking, bool interactive)
{
	LLM* llm = (LLM*)g_GameMemory.LLM;

	LLMConversationAllocation* allocation = (LLMConversationAllocation*)Pool_Alloc(llm->ConversationPool, sizeof(LLMConversationAllocation));
	allocation->Conversation = LLMConversation{};
	allocation->QueueNode = LLMConversationQueueNode{};

	allocation->Conversation.Allocation = allocation;
	allocation->Conversation.FullResponse.Data = (u8*)allocation->ResponseBuffer;

	// 'Good' seeds:
	// - 564813785432014620; (OLD)
	// - 14223917025361917505; (OLD)
	// - 2090457223099925108; (2026.11.11)
	allocation->Conversation.ID = Random_U64();
	allocation->Conversation.Temperature = temperature;

	allocation->Conversation.EnableThinking = enableThinking;
	allocation->Conversation.DecisionMode = decisionMode;
	allocation->Conversation.Interactive = interactive;

	allocation->QueueNode.Conversation = &allocation->Conversation;

	return &allocation->Conversation;
}

LLMStage* LLM_Conversation_AppendStage(LLMConversation* conversation, String stageName, String rawPrompt, LLMRole promptRole, LLMStageFlags flags)
{
	LLM* llm = (LLM*)g_GameMemory.LLM;

	LLMStageAllocation* allocation = (LLMStageAllocation*)Pool_Alloc(llm->StagePool, sizeof(LLMStageAllocation));

	LLMStage* stage = &allocation->Stage;
	MemoryZeroStruct(stage);

	stage->Allocation = allocation;
	stage->State = LLMStageState_NotSubmitted;
	stage->Name = stageName;
	stage->ID = Random_U64();

	// TODO(yarik): Refactor
	if (conversation->DecisionMode)
	{
		stage->Prompt = rawPrompt;
	}
	else if (promptRole == LLMRole_System)
	{
		conversation->DumbSystemPrompt.Data = (u8*)conversation->Allocation->DumbSystemPromptBuffer;
		conversation->DumbSystemPrompt.Size = LLM_FormatPrompt(rawPrompt,
			g_GameMemory.Config.LLMModelType,
			promptRole,
			false,
			true,
			conversation->Allocation->DumbSystemPromptBuffer, LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC);
		if (conversation->DumbSystemPrompt.Size < 1)
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Failed to format the dumb system prompt, may be too large!");
			return nullptr;
		}

		conversation->SmartSystemPrompt.Data = (u8*)conversation->Allocation->SmartSystemPromptBuffer;
		conversation->SmartSystemPrompt.Size = LLM_FormatPrompt(rawPrompt,
			g_GameMemory.Config.LLMModelType,
			promptRole,
			true,
			true,
			conversation->Allocation->SmartSystemPromptBuffer, LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC);
		if (conversation->SmartSystemPrompt.Size < 1)
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Failed to format the smart system prompt, may be too large!");
			return nullptr;
		}

		stage->Prompt = conversation->EnableThinking ? conversation->SmartSystemPrompt : conversation->DumbSystemPrompt;
	}
	else
	{
		u32 formattedPromptSize = LLM_FormatPrompt(rawPrompt,
			g_GameMemory.Config.LLMModelType,
			promptRole,
			false,
			!HAS_FLAGS(flags, LLMStageFlags_Grammar),
			allocation->PromptBuffer, LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC);
		if (formattedPromptSize < 1)
		{
			SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Failed to format the prompt, may be too large!");
			return nullptr;
		}
		stage->Prompt.Data = (u8*)allocation->PromptBuffer;
		stage->Prompt.Size = formattedPromptSize;
	}

	stage->Flags = flags;
	stage->PromptRole = promptRole;

	SDL_LockSpinlock(&conversation->Lock);
	{
		conversation->Stages.Count++;
		SLLQueuePush(conversation->Stages.First, conversation->Stages.Last, stage);

		// Only set CurrentStage, when appending first stage
		if (conversation->Stages.Last == conversation->Stages.First)
		{
			conversation->Stages.Current = stage;
		}
	}
	SDL_UnlockSpinlock(&conversation->Lock);

	return stage;
}

LLMStage* LLM_Conversation_AppendStageDecisionChoice(LLMConversation* conversation, String stageName, String state, String question, DecisionOptionList* options)
{
	Assert(conversation->DecisionMode && "Sanity Check");

	LLM* llm = (LLM*)g_GameMemory.LLM;

	LLMStageAllocation* allocation = (LLMStageAllocation*)Pool_Alloc(llm->StagePool, sizeof(LLMStageAllocation));

	LLMStage* stage = &allocation->Stage;
	MemoryZeroStruct(stage);

	stage->Allocation = allocation;
	stage->State = LLMStageState_NotSubmitted;
	stage->Name = stageName;
	stage->ID = Random_U64();

	// Format Prompt
	{
		String prompt = Desicion_FormatPrompt(g_GameMemory.FrameArena, state, question, options);
		MemoryCopy(allocation->PromptBuffer, prompt.Data, prompt.Size);
		stage->Prompt.Data = (u8*)allocation->PromptBuffer;
		stage->Prompt.Size = prompt.Size;
	}

	stage->Flags = LLMStageFlags_None;
	stage->PromptRole = LLMRole_User;
	
	stage->DecisionOptions = *options;

	SDL_LockSpinlock(&conversation->Lock);
	{
		SLLQueuePush(conversation->Stages.First, conversation->Stages.Last, stage);
		conversation->Stages.Count++;

		// Only set CurrentStage, when appending first stage
		if (conversation->Stages.Last == conversation->Stages.First)
		{
			conversation->Stages.Current = stage;
		}
	}
	SDL_UnlockSpinlock(&conversation->Lock);

	return stage;
}

void LLM_Conversation_Destroy(LLMConversation* conversation)
{
	SDL_LockSpinlock(&conversation->Lock);

	// Assert able to release
	{
		LLMStage* stage = conversation->Stages.First;
		while (stage != nullptr)
		{
			Assert(stage->State == LLMStageState_CompletedReleased);
		}
	}

	LLM* llm = (LLM*)g_GameMemory.LLM;

	// Free Stages
	LLMStage* stage = conversation->Stages.First;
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

	LLMStage* stage = conversation->Stages.First;
	while (stage != nullptr)
	{
		stage->State = LLMStageState_Queued;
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

u32 LLM_FormatPrompt(String rawPrompt, LLM_ModelType format, LLMRole role, bool enableThinking, bool addTurnStart, char* buffer, u64 bufferSize)
{
	String systemTurnStart = String{};
	String userTurnStart = String{};
	String modelTurnStart = String{};
	String turnEnd = String{};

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

	bool addThinking = role == LLMRole_System && enableThinking;
	String thinking = addThinking
		? STR("<|think|>")
		: STR("");

	String promptTurnStart = String{};
	if (addTurnStart)
	{
		promptTurnStart = role == LLMRole_System
			? systemTurnStart
			: userTurnStart;

	}

	if (role == LLMRole_System)
	{
		modelTurnStart = String{};
	}

	String formatted = Str_Format(g_GameMemory.FrameArena,
		addThinking
			?	"%S\n"
				"%S\n"
				"%S\n"
				"%S\n"
				"%S\n"
		
			:	"%S\n"
				"%S"
				"%S\n"
				"%S\n"
				"%S\n",
		promptTurnStart,
		thinking,
		rawPrompt,
		turnEnd,
		modelTurnStart);

	if (formatted.Size > bufferSize) return 0;

	MemoryCopy(buffer, formatted.Data, formatted.Size);
	return formatted.Size;
}