#pragma once
#include "Common.h"
#include <windows.h>
#include "Platform.h"

struct GameCode
{
	HMODULE DllHandle;
	FILETIME DllLastWriteTime;
	UniIO::Path TempDllPath;
	UniIO::Path SourceDllPath;
	GameUpdate* GameUpdate;
};