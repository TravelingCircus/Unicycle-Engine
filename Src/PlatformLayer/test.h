#include "Common.h"
#include <windows.h>

struct GameCode
{
	HMODULE DllHandle;
	FILETIME DllLastWriteTime;
	UniIO::Path TempDllPath;
	UniIO::Path SourceDllPath;
	void(*UpdateGame)();
};