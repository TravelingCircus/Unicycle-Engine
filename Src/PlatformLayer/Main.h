#pragma once
#include "CommonInclude.h"
#include "ImGui.h"
#include <backends/imgui_impl_sdl3.h>
#include <gtc/quaternion.hpp>
#include <windows.h>

#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#define GLM_FORCE_RADIANS

struct GameCode
{
	HMODULE DllHandle;
	FILETIME DllLastWriteTime;
	String TempDllPath;
	String SourceDllPath;

	GameStart* GameStart;
	GameUpdate* GameUpdate;
};

int main(int argc, char* argv[]);
