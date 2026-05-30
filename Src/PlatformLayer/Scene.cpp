#include "Scene.h"

#include "Entity.h"
#include "Assets.h"
#include "Serialization.h"

extern GameMemory g_GameMemory;

void SceneManager_Init(GameMemory* gameMemory)
{
	SceneManager* sceneManager = (SceneManager*)Arena_Alloc(gameMemory->FrameArena, sizeof(SceneManager));
	*sceneManager = SceneManager{};
	gameMemory->SceneManager = sceneManager;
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
			String sceneDirName = Str_FromU64(sceneManager->DeferredCommand.Load.Target.Id);
			sceneDirName = Str_Concat(sceneDirName, Str_FromCStr("_"));
			sceneDirName = Str_Concat(sceneDirName, sceneManager->DeferredCommand.Load.Target.Name);

			Path sceneDir = Path_Format(g_GameMemory.Config.DataPath);
			sceneDir = Path_Append(sceneDir, Path_Format(SCENES_DIR_NAME));
			sceneDir = Path_Append(sceneDir, Path_Format(sceneDirName));

			u32 fileCount = 0;
			Path* files = Path_ListFiles(sceneDir, &fileCount);

			Marker marker = Arena_Marker(g_GameMemory.FrameArena);

			Entities* world = (Entities*)g_GameMemory.Entities;
			for (u32 i = 0; i < fileCount; i++)
			{
				Path file = files[i];
				FileExtension::Enum extension = Path_GetExtension(file);

				switch (extension)
				{
					case FileExtension::NTT:
					{
						u64 bytesRead = 0;
						u8* bytes = File_Read(Path_Append(sceneDir, file), Wrap(AllocatorType::Arena, g_GameMemory.FrameArena), &bytesRead);
						if (bytesRead < 1) break;
						
						Entity entity = DeserializeEntity(Str((char*)bytes, bytesRead), g_GameMemory.PermanentArena);
						u32 index = ENTITY_IDX(entity.Handle);
						world->Entities[index] = entity;
						world->FurthermostEntityIndex = Max(index, world->FurthermostEntityIndex);
						world->EntitiesCount++;

						if (Entity_Get(entity.Parent)->Type == EntityType_Root && entity.PrevSibling == ENTITY_NIL_HANDLE)
						{
							world->Entities[1].FirstChild = entity.Handle;
						}

						Entity_Get(entity.Handle)->WorldTRS = Entity_GetWorldTransform(entity.Handle);
					}
					break;
				}

				Arena_Free(g_GameMemory.FrameArena, marker);
			}

			world->NextFreeIndex = world->FurthermostEntityIndex + 1;
		}
		break;

		case SceneCommand_Save:
		{
			String sceneDirName = Str_FromU64(sceneManager->Current.Id);
			sceneDirName = Str_Concat(sceneDirName, Str_FromCStr("_"));
			sceneDirName = Str_Concat(sceneDirName, sceneManager->Current.Name);

			Path sceneDir = Path_Format(g_GameMemory.Config.DataPath);
			sceneDir = Path_Append(sceneDir, Path_Format(SCENES_DIR_NAME));
			sceneDir = Path_Append(sceneDir, Path_Format(sceneDirName));

			Path_CreateDirectory(sceneDir);
			
			EntityIterator entities = Entity_Iterator(EntityIteratorType_Hierarchical);
			while (Entity_IteratorNext(&entities))
			{
				String fileName = Str_FromU64(entities.Current);
				fileName = Str_Concat(fileName, Str_FromCStr("_"));
				fileName = Str_Concat(fileName, Entity_Get(entities.Current)->Name);
				fileName = Str_Concat(fileName, Str_FromCStr(".ntt"));
				Path entityPath = Path_Append(sceneDir, Path_Format(fileName));

				String serializedEntity = SerializeEntity(entities.Current, g_GameMemory.FrameArena);

				File_Write(entityPath, serializedEntity.Chars, serializedEntity.Size);
			}
		}
		break;

		default:
			Assert(false && "Unsupported Scene Command!");
	}

	sceneManager->DeferredCommand = SceneCommand{};
}

void SceneManager_SaveCurrent()
{
	SceneManager* sceneManager = (SceneManager*)g_GameMemory.SceneManager;

	sceneManager->DeferredCommand.Type = SceneCommand_Save;
}

bool SceneManager_Load(u64 id)
{
	SceneManager* sceneManager = (SceneManager*)g_GameMemory.SceneManager;
	
	u32 count = 0;
	Scene* scenes = SceneManager_ListAll(g_GameMemory.FrameArena, &count);

	for (u32 i = 0; i < count; i++)
	{
		if (scenes[i].Id != id) continue;

		sceneManager->DeferredCommand.Type = SceneCommand_Load;
		sceneManager->DeferredCommand.Load.Target = scenes[i];
		return true;
	}

	return false;
}

Scene* SceneManager_CreateNew(String name, bool switchToNew)
{
	return nullptr;
}

void SceneManager_Delete(Scene* scene)
{
}

Scene* SceneManager_ListAll(Arena* arena, u32* outCount)
{
	Path scenesDir = Path_Format(g_GameMemory.Config.DataPath);
	scenesDir = Path_Append(scenesDir, Path_Format(SCENES_DIR_NAME));

	Path* subDirs = Path_ListSubdirs(scenesDir, outCount);

	Scene* out = (Scene*)Arena_Alloc(arena, sizeof(Scene)* *outCount);

	for (u32 i = 0; i < *outCount; i++)
	{
		u64 id = 0;
		char name[513] = { 0 };

		if (sscanf(Str_ToCStr(subDirs[i].Path), "%llu_%512s", &id, name) == 2)
		{
			out[i].Id = id;
			out[i].Name = Str_Copy(Str_FromCStr(name), arena);
		}
	}

	return out;
}
