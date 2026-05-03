#pragma once
#include "Common.h"
#include "Platform.h"

struct Scene
{
	u64 Id;
	String Name;
	// Level zones, etc
};

struct SceneManager
{
	Scene Current;
};

void SceneManager_Init(GameMemory* gameMemory);

bool SceneManager_SaveCurrent();
bool SceneManager_Load(u64 id);
Scene* SceneManager_CreateNew(String name, bool switchToNew);
void SceneManager_Delete(Scene* scene);
u32 SceneManager_ListAll(Memory::Arena* arena, Scene* outScenes);