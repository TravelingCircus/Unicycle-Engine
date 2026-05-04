#include "Scene.h"

void SceneManager_Init(GameMemory* gameMemory)
{
}

bool SceneManager_SaveCurrent()
{
	return false;
}

bool SceneManager_Load(u64 id)
{
	return false;
}

Scene* SceneManager_CreateNew(String name, bool switchToNew)
{
	return nullptr;
}

void SceneManager_Delete(Scene* scene)
{
}

u32 SceneManager_ListAll(Memory::Arena* arena, Scene* outScenes)
{
	return 0;
}
