#include "Scene.h"

#include "Entity.h"
#include "Serialization.h"

extern GameMemory g_GameMemory;

void SceneManager_Init(GameMemory* gameMemory)
{
	
}

void SceneManager_HandleDeferredCommand()
{
	SceneManager* sceneManager = (SceneManager*)g_GameMemory.SceneManager;

	switch (sceneManager->DeferredCommand.Type)
	{
		case SceneCommand_Invalid:
			return;

		case SceneCommand_Load:
		{

		}
		break;

		case SceneCommand_Save:
		{
			UniIO::Path sceneDir = UniIO::Path_Format("Scenes/");

			EntityIterator entities = Entity_Iterator(EntityIteratorType_Hierarchical);
			while (Entity_IteratorNext(&entities))
			{
				String serializedEntity = SerializeEntity(entities.Current, g_GameMemory.FrameArena);
				
			}
		}
		break;

		default:
			Assert(false && "Unsupported Scene Command!");
	}
}

void SceneManager_SaveCurrent()
{
	SceneManager* sceneManager = (SceneManager*)g_GameMemory.SceneManager;

	sceneManager->DeferredCommand.Type = SceneCommand_Save;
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

Scene* SceneManager_ListAll(Memory::Arena* arena, u32* outCount)
{
	return 0;
}
