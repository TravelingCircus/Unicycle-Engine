#include <stdio.h>

extern "C" __declspec(dllexport) void UpdateGame()
{
	printf("UpdateGame\n");
}