#include "LLM.h"
#include <llama.h>

void LLM_Test()
{
	printf("llama_ftype_name: %s\n", llama_ftype_name(LLAMA_FTYPE_MOSTLY_Q4_0));
}