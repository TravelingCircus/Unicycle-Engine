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

progress: "Progress: " text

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
	llm->ConversationPool = Pool_InitAllocator(backingAllocator, sizeof(LLMConversationAllocation), 2);
	llm->StagePool = Pool_InitAllocator(backingAllocator, sizeof(LLMStageAllocation), 128);

	llm->Params.ModelPath = g_GameMemory.Config.LLMPath;
	llm->Params.TotalKVCacheTokens = LLM_MAX_TOKENS_PER_CONVERSATION;
	llm->Params.LayersToOffloadToGPU = 999;
	llm->Params.SequenceCount = 2;
	llm->Params.MaxBatchSize = 512;	

	for (u32 i = 0; i < Min(llm->Params.SequenceCount, LLM_MAX_SEQUENCES_ARENAS); i++)
	{
		llm->SequencesArenas[i] = Arena_InitAllocator(backingAllocator, LLM_MAX_TOKENS_PER_CONVERSATION * LLM_CHARS_PER_TOKEN_HEURISTIC, AllocatorFlags_None);
	}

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
		contextParams.n_seq_max = llm->Params.SequenceCount;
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
	Arena* sequenceArena = llm->SequencesArenas[sequenceIndex];			\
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
	Arena_Clear(sequenceArena);											\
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
sequencePtr->Conversation->CurrentStage->State = errorState;				\
SDL_UnlockSpinlock(&sequencePtr->Conversation->Lock);
//-----------------------------------------------------------------------------------

	u32 batchSize = llm->Params.MaxBatchSize;
	llama_batch batch = llama_batch_init(batchSize, 0, 1);

	while (g_IsGameRunning && !llm->StopSignaled)
	{
		for (u32 s = 0; s < llm->Params.SequenceCount; s++)
		{
			LLMSequence* sequence = &llm->Sequences[s];

			bool startedNewStage = false;

			if (sequence->State == LLMSequeceState_Free && SDL_GetAtomicPointer((void**)&llm->ConversationQueue.First) != nullptr)
			{
				SDL_LockSpinlock(&llm->ConversationQueue.Lock);

				if (llm->ConversationQueue.First != nullptr)
				{
					MemoryZero(sequence, offsetof(LLMSequence, ConversationTokens));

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
					LLMStage* stage = sequence->Conversation->FirstStage;
					while (stage != nullptr)
					{
						stage->State = LLMStageState_CompletedReleased;
						stage = stage->Next;
					}
					RESET_SEQUENCE(s);
				}
				else if (sequence->Conversation->CurrentStage->Next != nullptr)
				{
					sequence->Conversation->CurrentStage = sequence->Conversation->CurrentStage->Next;
					startedNewStage = true;
				}

				SDL_UnlockSpinlock(&sequence->Conversation->Lock);
			}

			if (!startedNewStage) continue;

			LLMConversation* conversation = sequence->Conversation;
			LLMStage* stage = conversation->CurrentStage;

			// Create Samplers
			if (HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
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
					Arena* temp = llm->SequencesArenas[s];
					Marker marker = Arena_Marker(temp);

					String message = sequence->PromptTokenCount == 0
						? STR("Tokenized prompt was 0 tokens long!\n")
						: Str_Format(temp, "Failed to tokenize a prompt. The number of tokens that would have been returned: %u\n", sequence->PromptTokenCount);

					ABORT_STAGE(s, LLMStageState_ErrorTokenizeFailed, message);

					Arena_Free(temp, marker);

					continue;
				}

				sequence->ConversationTokenCount += sequence->PromptTokenCount;
			}

			stage->StartTime = (f32)SDL_GetTicksNS() / 1000000000.0f;

			SDL_LockSpinlock(&conversation->Lock);
			stage->State = LLMStageState_Generating;
			SDL_UnlockSpinlock(&conversation->Lock);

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
			SDL_LogWarn(SDL_LOG_CATEGORY_ERROR, "Decode failed! Cancelling affected sequences!\n");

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
			LLMStage* stage = conversation->CurrentStage;

			bool doneGenerating = false;

			if (sequence->State == LLMSequeceState_Generating && sequence->LogitIndex >= 0)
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
			else if (sequence->State == LLMSequeceState_Decoding && HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly))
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
				if (isLastStage && !sequence->Conversation->Interactive)
				{
					exitState = LLMStageState_CompletedReleased;
					RESET_SEQUENCE(s);
					
					// Save conversation into a file
					Editor* editor = (Editor*)g_GameMemory.Editor;
					if (editor->AIDebugger.SaveConversationsToDisk)
					{
						Arena* sequenceArena = llm->SequencesArenas[s];

						// Construct path
						String writePath = String{};
						{
							SDL_Time time = 0;
							SDL_GetCurrentTime(&time);
							SDL_DateTime dateTime = SDL_DateTime{};
							SDL_TimeToDateTime(time, &dateTime, true);

							String dataRelativePath = Str_Format(sequenceArena,
								DATA_DIR_NAME "/" CONVERSATIONS_DIR_NAME "/%i%02i%02i_%02i%02i%02i_%I64u.txt",
								dateTime.year, dateTime.month, dateTime.day,
								dateTime.hour, dateTime.minute, dateTime.second,
								conversation->ID);
							writePath = Path_DataRelativeToDataStyle(dataRelativePath, sequenceArena);
						}

						// Construct list of prompts and responses
						StringList conversationList = StringList{};
						{
							// Add system prompt
							Str_List_Push(&conversationList,
								conversation->EnableThinking
								? conversation->SmartSystemPrompt
								: conversation->DumbSystemPrompt,
								sequenceArena);

							LLMStage* pastStage = conversation->FirstStage->PromptRole == LLMRole_System
								? conversation->FirstStage->Next
								: conversation->FirstStage;
							while (pastStage != conversation->LastStage)
							{
								if (!HAS_FLAGS(pastStage->Flags, LLMStageFlags_DecodeOnly))
								{
									Str_List_Push(&conversationList, pastStage->Prompt, sequenceArena);
									Str_List_Push(&conversationList, pastStage->Response, sequenceArena);
								}

pastStage = pastStage->Next;
							}

							if (!HAS_FLAGS(pastStage->Flags, LLMStageFlags_DecodeOnly))
							{
								Str_List_Push(&conversationList, conversation->LastStage->Prompt, sequenceArena);
								Str_List_Push(&conversationList, conversation->LastStage->Response, sequenceArena);
							}
						}

						SDL_Log("Saving LLM Conversation %llu into a file: " STR_FMT, conversation->ID, STR_ARG(writePath));
						File_Write(writePath, &conversationList);

						Arena_Clear(sequenceArena);
					}
				}
				else
				{
					exitState = LLMStageState_CompletedAwaiting;
					sequence->State = LLMSequeceState_Waiting;

					if (!HAS_FLAGS(stage->Flags, LLMStageFlags_DecodeOnly) && conversation->EnableThinking)
					{
						String cleanResponse = String{};

						u8* current = stage->Response.Data;
						u8* stringEnd = stage->Response.Data + stage->Response.Size;
						while (current < stringEnd)
						{
							bool skippedReasoning = false;

							if (HAS_FLAGS(stage->Flags, LLMStageFlags_Grammar))
							{
								skippedReasoning = true;
							}
							else
							{
								// Skip all reasoning
								while (current < stringEnd)
								{
									if ((*current == '|') && (*(current + 1) == '>'))
									{
										skippedReasoning = true;
										current += 2;
										break;
									}

									current++;
								}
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

						if (cleanResponse.Size > 0)
						{
							stage->CleanResponse = cleanResponse;

							llama_memory_t memory = llama_get_memory(llm->Context);
							llama_memory_seq_rm(memory, (llama_seq_id)s, -1, -1);

							Arena* sequenceArena = llm->SequencesArenas[s];

							StringList list = StringList{};
														
							if (HAS_FLAGS(stage->Flags, LLMStageFlags_Grammar))
							{
								Str_List_Push(&list,
									conversation->EnableThinking
									? conversation->SmartSystemPrompt
									: conversation->DumbSystemPrompt,
									sequenceArena);

								LLMStage* pastStage = conversation->FirstStage->PromptRole == LLMRole_System
									? conversation->FirstStage->Next
									: conversation->FirstStage;
								while (pastStage != conversation->CurrentStage)
								{
									if (HAS_FLAGS(pastStage->Flags, LLMStageFlags_DecodeOnly))
									{
										// Skip
									}
									else if (HAS_FLAGS(pastStage->Flags, LLMStageFlags_Grammar))
									{
										//Str_List_Push(&list, STR("<|turn>user\n"), sequenceArena);
										//Str_List_Push(&list, g_FormalizationPrompt, sequenceArena);
										//Str_List_Push(&list, STR("<turn|>\n"), sequenceArena);
										//Str_List_Push(&list, STR("<|turn>model\n"), sequenceArena);
										Str_List_Push(&list, pastStage->CleanResponse, sequenceArena);
										Str_List_Push(&list, STR("<turn|>\n"), sequenceArena);
									}
									else
									{
										Str_List_Push(&list, pastStage->Prompt, sequenceArena);
										//Str_List_Push(&list, pastStage->CleanResponse, sequenceArena);
										//Str_List_Push(&list, STR("<turn|>\n"), sequenceArena);
									}

									pastStage = pastStage->Next;
								}

								//Str_List_Push(&list, STR("<|turn>user\n"), sequenceArena);
								//Str_List_Push(&list, g_FormalizationPrompt, sequenceArena);
								//Str_List_Push(&list, STR("<turn|>\n"), sequenceArena);
								//Str_List_Push(&list, STR("<|turn>model\n"), sequenceArena);
								Str_List_Push(&list, stage->CleanResponse, sequenceArena);
								Str_List_Push(&list, STR("<turn|>\n"), sequenceArena);

								StringJoin join = StringJoin{};
								String fullPrompt = Str_List_Join(&list, &join, sequenceArena);

								sequence->NextPosition = 0;
								stage->Next->Prompt = String{};

								MemoryZero(stage->Next->Allocation->PromptBuffer, LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC);
								MemoryCopy(stage->Next->Allocation->PromptBuffer, fullPrompt.Data, fullPrompt.Size);
								stage->Next->Prompt.Data = (u8*)stage->Next->Allocation->PromptBuffer;
								stage->Next->Prompt.Size = fullPrompt.Size;
								
								stage->Next->CleanResponse = stage->Response;
								stage->Next->Response = stage->Response;
							}
							else if (stage->Next->Next != nullptr && HAS_FLAGS(stage->Next->Next->Flags, LLMStageFlags_Grammar))
							{
								LLMStage* nextStage = stage->Next->Next;

								Str_List_Push(&list, STR("<|turn>user\n"), sequenceArena);
								Str_List_Push(&list, cleanResponse, sequenceArena);
								Str_List_Push(&list, STR("\n"), sequenceArena);
								Str_List_Push(&list, g_FormalizationPrompt, sequenceArena);
								Str_List_Push(&list, STR("<turn|>\n"), sequenceArena);
								Str_List_Push(&list, STR("<|turn>model\n"), sequenceArena);

								StringJoin join = StringJoin{};
								String fullPrompt = Str_List_Join(&list, &join, sequenceArena);

								sequence->NextPosition = 0;
								stage->Next->Prompt = String{};

								MemoryZero(stage->Next->Next->Allocation->PromptBuffer, LLM_MAX_TOKENS_PROMPT * LLM_CHARS_PER_TOKEN_HEURISTIC);
								MemoryCopy(stage->Next->Next->Allocation->PromptBuffer, fullPrompt.Data, fullPrompt.Size);
								stage->Next->Next->Prompt.Data = (u8*)stage->Next->Next->Allocation->PromptBuffer;
								stage->Next->Next->Prompt.Size = fullPrompt.Size;
							}
							else
							{
								if (HAS_FLAGS(stage->Flags, LLMStageFlags_DisableThinkingPF))
								{
									conversation->EnableThinking = false;
								}
								Str_List_Push(&list,
									conversation->EnableThinking
									? conversation->SmartSystemPrompt
									: conversation->DumbSystemPrompt,
									sequenceArena);

								LLMStage* pastStage = conversation->FirstStage->PromptRole == LLMRole_System
									? conversation->FirstStage->Next
									: conversation->FirstStage;
								while (pastStage != conversation->CurrentStage)
								{
									Str_List_Push(&list, pastStage->Prompt, sequenceArena);
									pastStage = pastStage->Next;
								}

								Str_List_Push(&list, stage->Prompt, sequenceArena);
								Str_List_Push(&list, cleanResponse, sequenceArena);
								Str_List_Push(&list, STR("<turn|>"), sequenceArena);

								StringJoin join = StringJoin{};
								String fullPrompt = Str_List_Join(&list, &join, sequenceArena);

								stage->Next->CleanResponse = cleanResponse;

								sequence->NextPosition = 0;
								stage->Next->Prompt = fullPrompt;
							}
						}
					}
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

LLMConversation* LLM_Conversation_Create(bool enableThinking, bool interactive)
{
	LLM* llm = (LLM*)g_GameMemory.LLM;

	LLMConversationAllocation* allocation = (LLMConversationAllocation*)Pool_Alloc(llm->ConversationPool, sizeof(LLMConversationAllocation));
	allocation->Conversation = LLMConversation{};
	allocation->QueueNode = LLMConversationQueueNode{};

	allocation->Conversation.Allocation = allocation;
	allocation->Conversation.FullResponse.Data = (u8*)allocation->ResponseBuffer;

	allocation->Conversation.ID = Random_U64();

	allocation->Conversation.EnableThinking = enableThinking;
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

	if (promptRole == LLMRole_System)
	{
		conversation->DumbSystemPrompt.Data = (u8*)conversation->Allocation->DumbSystemPromptBuffer;
		conversation->DumbSystemPrompt.Size = LLM_FormatPrompt(rawPrompt,
			g_GameMemory.Config.LLMModelType,
			promptRole,
			false,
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
		SLLQueuePush(conversation->FirstStage, conversation->LastStage, stage);

		// Only set CurrentStage, when appending first stage
		if (conversation->LastStage == conversation->FirstStage)
		{
			conversation->CurrentStage = stage;
		}
	}
	SDL_UnlockSpinlock(&conversation->Lock);

	if (!HAS_FLAGS(flags, LLMStageFlags_DecodeOnly) && conversation->EnableThinking)
	{
		LLM_Conversation_AppendStage(conversation, STR("Decoding Response"), String{}, LLMRole_User, LLMStageFlags_DecodeOnly);
	}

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
			Assert(stage->State == LLMStageState_CompletedReleased);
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

u32 LLM_FormatPrompt(String rawPrompt, LLM_ModelType format, LLMRole role, bool enableThinking, char* buffer, u64 bufferSize)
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

	String promptTurnStart = role == LLMRole_System
		? systemTurnStart
		: userTurnStart;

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