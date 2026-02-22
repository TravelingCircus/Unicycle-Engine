#pragma once
#include "Common.h"
#include <windows.h>
#include "Platform.h"
#include "ImGui.h"
#include "imgui_impl_sdl3.h"
#include <gtc/quaternion.hpp>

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

int main(int argc, char* argv[]);
