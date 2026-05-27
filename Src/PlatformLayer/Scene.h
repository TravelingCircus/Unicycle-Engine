#pragma once
#include "Common.h"
#include "Platform.h"

struct Scene
{
	u64 Id;
	String Name;
	// Level zones, etc
};

enum SceneCommandType
{
	SceneCommand_Invalid = 0,
	SceneCommand_Load	 = 1,
	SceneCommand_Save	 = 2,
};

struct SceneCommand
{
	SceneCommandType Type;

	union
	{
		struct
		{
			Scene Target;
		} Load;
		
	};
};

struct SceneManager
{
	Scene Current;

	SceneCommand DeferredCommand;
};

void SceneManager_Init(GameMemory* gameMemory);
void SceneManager_HandleDeferredCommand();

Scene* SceneManager_ListAll(Memory::Arena* arena, u32* outCount);

// NOTE(nashik): The execution of the following commands is deferred to the end 
//				 of the frame to avoid breaking the normal execution flow.
void SceneManager_SaveCurrent();
bool SceneManager_Load(u64 id);
Scene* SceneManager_CreateNew(String name, bool switchToNew);
void SceneManager_Delete(Scene* scene);