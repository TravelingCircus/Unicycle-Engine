#pragma once
#include "Common.h"
#include <windows.h>
#include "Platform.h"

#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#define GLM_FORCE_RADIANS

struct GameCode
{
	HMODULE DllHandle;
	FILETIME DllLastWriteTime;
	UniIO::Path TempDllPath;
	UniIO::Path SourceDllPath;
	GameUpdate* GameUpdate;
};