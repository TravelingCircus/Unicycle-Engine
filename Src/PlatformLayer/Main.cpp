#include "Main.h"

#include <SDL3/SDL.h>
#include <chrono>

#include "Entity.h"
#include "Rendering.h"
#include "Physics.h"
#include "Assets.h"
#include "Input.h"
#include "Navigation.h"
#include "Serialization.h"
#include "Editor.h"
#include "DetourNavMeshQuery.h"

#ifndef BIN_NAME
#define BIN_NAME "PlatformLayer.exe"
#endif


static Page s_PageAllocator;
static GameCode s_GameCode;
static bool s_IsRunning;

GameMemory g_GameMemory;

FILETIME Win32GetLastWriteTime(const char* fileName)
{
    FILETIME lastWriteTime = {};

    WIN32_FILE_ATTRIBUTE_DATA fileData;
    if (GetFileAttributesExA(fileName, GetFileExInfoStandard, &fileData))
    {
        lastWriteTime = fileData.ftLastWriteTime;
    }

    return (lastWriteTime);
}

// NOTE(yarik): Returns: 1 - OK, 0 - BAD
bool Win32LoadGameCode(const char* sourceDllPath, const char* tempDllPath, GameCode* gameCode)
{
    gameCode->DllLastWriteTime = Win32GetLastWriteTime(sourceDllPath);

    BOOL copyResult = CopyFileA(sourceDllPath, tempDllPath, FALSE);

    if (copyResult)
    {
        gameCode->DllHandle = LoadLibraryA(tempDllPath);
        if (gameCode->DllHandle)
        {    
            gameCode->GameUpdate = (GameUpdate*)GetProcAddress(gameCode->DllHandle, "UpdateGame");

            SDL_Log("Game DLL Loaded!\n");
        }
    }
    
    if (!copyResult || !gameCode->DllHandle)
    {
        gameCode->GameUpdate = GameUpdateStub;

        // Print error
        {
            u32 errorCode = GetLastError();

            // Converts a GetLastError() code to a human-readable string. 
            LPTSTR messageBuffer = NULL;
            DWORD bufferLength = FormatMessageW(
                FORMAT_MESSAGE_ALLOCATE_BUFFER |            // Allocate buffer dynamically  
                FORMAT_MESSAGE_FROM_SYSTEM |                // Use system message tables  
                FORMAT_MESSAGE_IGNORE_INSERTS,              // Ignore format specifiers  
                NULL,                                       // No custom source (system messages)  
                errorCode,                                  // Error code from GetLastError()  
                MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),  // Default language  
                (LPTSTR)&messageBuffer,                     // Output buffer  
                0,                                          // nSize = 0 (allocated by function)  
                NULL                                        // No arguments  
            );

            if (bufferLength == 0)
            {
                // Handle failure: FormatMessage itself failed.
                SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load Game Code Dll:\n\tError code: %u\n\tError message: FAILED TO RETRIEVE\n", errorCode);
            }
            else
            {
                SDL_LogError(SDL_LOG_CATEGORY_ERROR, "Failed to load Game Code Dll:\n\tError code: %u\n\tError message: %ls\n", errorCode, messageBuffer);
            }

            LocalFree(messageBuffer);
        }
    }

    return gameCode->DllHandle != 0;
}

void Win32UnloadGameCode(GameCode* gameCode)
{
    gameCode->GameUpdate = GameUpdateStub;

    if (gameCode->DllHandle != 0)
    {
        BOOL freeResult = FreeLibrary(gameCode->DllHandle);
        gameCode->DllHandle = 0;
    }
}

PLATFORM_PLACEHOLDER_FUNCTION(SayHelloFromPlatformLayer)
{
    SDL_Log("Hello from Platform Layer!\n");
}

void EnqueueEntityDraw(EntityHandle entityHandle)
{
    Assets* assets = (Assets*)g_GameMemory.Assets;
    Editor* editor = (Editor*)g_GameMemory.Editor;

    EntityIteratorFlags iteratorFlags = EntityIteratorFlags_Hierarchical_SkipDisabled;
    EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, iteratorFlags);
    while (Entity_IteratorNext(&iterator))
    {
        Entity* currentEntity = Entity_Get(iterator.Current);
        
        Assert(currentEntity->Enabled && "Sanity check");

        if (HAS_FLAGS(currentEntity->Components, EntityComponent_Renderer))
        {
            Model* model = &Assets_Get(currentEntity->Graphics.ModelId, AssetType_Model)->Model;

            for (i32 i = 0; i < model->MeshCount; i++)
            {
                Mesh* mesh = &Assets_Get(model->Meshes[i], AssetType_Mesh)->Mesh;
                Material* material = &Assets_Get(currentEntity->Graphics.MaterialsIds[i], AssetType_Material)->Material;

                RenderPacket packet = RenderPacket{};

                packet.Mesh = mesh;
                packet.Material = currentEntity->Handle == editor->SelectedEntity
                    ? &Assets_Get(assets->Engine.Materials.Default, AssetType_Material)->Material
                    : material;
                packet.EntityHandle = currentEntity->Handle;
                packet.Transform = currentEntity->WorldTRS;

                if (packet.Material->IsOpaque) Renderer_EnqueueDraw(&packet, 1, RenderStage_Opaque);
                else Renderer_EnqueueDraw(&packet, 1, RenderStage_Transparent);
            }
        }
    }
}

void Game_Update(GameMemory* gameMemory)
{
    World* world = (World*)gameMemory->World;
    Input* input = (Input*)gameMemory->Input;
    Editor* editor = (Editor*)gameMemory->Editor;

    // TODO(yarik): This is stupid, but it works for now. Read NOTE bellow for more info.
    bool capturedScientistThisFrame = false;

    EntityIterator entityIterator = Entity_Iterator(EntityIteratorType_Linear);
    while (Entity_IteratorNext(&entityIterator))
    {
        Entity* currentEntity = Entity_Get(entityIterator.Current);

        switch (currentEntity->Type)
        {
            case EntityType_Player:
            {
                Entity* player = currentEntity;

                if (world->ControlledEntity == world->Player && world->ControlPlayer)
                {
                    f32 speed = 1.5f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(player->Rigidbody.Ptr, velocity);

                    if (input->Keys[KEYCODE_F].Pressed)
                    {
                        EntityIterator targetIterator = Entity_Iterator(EntityIteratorType_Linear);
                        while (Entity_IteratorNext(&targetIterator))
                        {
                            Entity* target = Entity_Get(targetIterator.Current);

                            glm::vec3 playerPos = Entity_BuildWorldTRS(player->Handle)[3];
                            glm::vec3 targetPos = Entity_BuildWorldTRS(target->Handle)[3];
                            f32 distance = glm::length(targetPos - playerPos);

                            if (target->Type == EntityType_Scientist
                                && target->Alive
                                && distance <= 1.0f)
                            {
                                capturedScientistThisFrame = true;

                                player->Enabled = false;

                                target->AI.IsActive = false;
                                
                                world->ControlledEntity = target->Handle;
                                                                
                                Physics_SetVelocity(player->Rigidbody.Ptr, glm::vec3(0.0f));
                                
                                break;
                            }
                        }
                    }
                }
            }
            break;
            
            case EntityType_Scientist:
            {
                Entity* scientist = currentEntity;
                
                if (scientist->Handle == world->ControlledEntity && world->ControlPlayer)
                {
                    // NOTE(yarik): Jump out of Scientist
                    if (input->Keys[KEYCODE_F].Pressed
                        && !capturedScientistThisFrame) // NOTE(yarik): If Scientist comes after Player in EntityIterator,
                                                        //              then this code would fire right after the Player code and
                                                        //              Player would jump out of scientist immediately.
                                                        //
                                                        // TODO(yarik): This is stupid, we should delay execution of that code 
                                                        //              to the end of a frame, but it works for now.
                    {                        
                        Entity* player = Entity_Get(world->Player);
                        Assert(player->Type == EntityType_Player && "World->Player->Type != EntityType_Player");

                        world->ControlledEntity = world->Player;

                        scientist->Alive = false;
                        Physics_ChangeRigidBodyType(scientist->Rigidbody.Ptr, RigidbodyType_Dynamic);
                        Physics_SetVelocity(scientist->Rigidbody.Ptr, glm::vec3(5.0f, 7.5f, -3.5f));

                        // FIXME(yarik): This is stupid as fuck and should be packed into the Physics_ChangeRigidBodyType().
                        scientist->Rigidbody.BodyType = RigidbodyType_Dynamic;

                        player->Enabled = true;
                        if (HAS_FLAGS(player->Components, EntityComponent_Rigidbody))
                        {
                            scientist->WorldTRS = Entity_BuildWorldTRS(scientist->Handle);
                            Entity_SetWorldTransform(player->Handle, &scientist->WorldTRS);

                            // NOTE(yarik): Add a little offset in order to not to spawn in Scientist
                            Transform scientistWorldPose = Entity_GetWorldPose(scientist->Handle);
                            scientistWorldPose.Position.x += 0.1f;

                            Physics_Teleport(player->Rigidbody.Ptr, scientistWorldPose.Position, scientistWorldPose.Rotation);
                        }
                    }
                    else // NOTE(yarik): Control Scientist
                    {
                        f32 speed = 1.4f;
                        glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                        Physics_SetVelocity(scientist->Rigidbody.Ptr, velocity);
                    }
                }
                else if(scientist->Handle == editor->SelectedEntity
                        && !scientist->AI.IsActive
                        && world->ControlAI)
                {
                    f32 speed = 1.4f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(scientist->Rigidbody.Ptr, velocity);
                }
            }
            break;

            default:
                break;
        }
    }
}

int main(int argc, char* argv[])
{
    Page_InitInPlace(&s_PageAllocator, GiB(8), GiB(3));
    Allocator backingAllocator = Allocator{};
    backingAllocator.Type = AllocatorType::Page;
    backingAllocator.Page = &s_PageAllocator;

    g_GameMemory = {};
    g_GameMemory.PermanentArena = Arena_InitAllocator(backingAllocator, GiB(1), AllocatorFlags::AllowChaining);
    g_GameMemory.FrameArena = Arena_InitAllocator(backingAllocator, GiB(1), AllocatorFlags::None);

    g_GameMemory.RandomState = 0x123456789abcdefULL ^ (u64)time(NULL);

    SDL_SetLogPriority(SDL_LOG_CATEGORY_RENDER, SDL_LOG_PRIORITY_VERBOSE);
    SDL_SetAppMetadata("Krisa", "v0.0.1", "com.circus.krisa");
    Assert(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_VIDEO) && "SDL failed to initialize!");

    // Loading the config
    {
        Config defaultConfig{};
        {
            defaultConfig.WindowSize = glm::vec2(1600, 900);
            defaultConfig.DataPath = Str_FromCStr("Data");
        }

        bool loaded = false;

        Path configPath = GetConfigFilePath();
        if (!Path_Exists(configPath)) goto SaveDefaultConfig;

        u64 readBytes = 0;
        u8* bytes = File_Read(configPath, Wrap(AllocatorType::Arena, g_GameMemory.FrameArena), &readBytes);
        if (readBytes < 1 || bytes == nullptr) goto SaveDefaultConfig;

        String serialized = Str((char*)bytes, readBytes);
        if (!DeserializeConfig(serialized, &g_GameMemory.Config, g_GameMemory.PermanentArena)) goto SaveDefaultConfig;

        loaded = true;

        // Validation
        {
            bool windowSizeValid = 
                g_GameMemory.Config.WindowSize.x > 0 
                && g_GameMemory.Config.WindowSize.y > 0;
            if (!windowSizeValid)
            {
                g_GameMemory.Config.WindowSize = defaultConfig.WindowSize;
            }

            Path dataPath = Path_Format(g_GameMemory.Config.DataPath);
            bool dataPathValid =
                g_GameMemory.Config.DataPath.Size > 0
                && Path_Target(dataPath) == PathTarget::Directory
                && Path_Exists(dataPath);
            if (!dataPathValid)
            {
                g_GameMemory.Config.DataPath = defaultConfig.DataPath;
                Path_CreateDirectory(Path_Format(g_GameMemory.Config.DataPath));
            }
        }

    SaveDefaultConfig:
        if (!loaded)
        {
            Path dataDir = Path_Format(defaultConfig.DataPath);
            Path_CreateDirectory(dataDir);

            String serialized = SerializeConfig(&defaultConfig, g_GameMemory.FrameArena);
            File_Write(configPath, serialized.Chars, serialized.Size);

            g_GameMemory.Config = defaultConfig;
        }
    }

    g_GameMemory.TimeScale = 1.0f;

    g_GameMemory.PlatformApi = {};
    g_GameMemory.PlatformApi.PlaceholderFunction = SayHelloFromPlatformLayer;

    // Load Game Code
    {
        Path sourceDllPath = Path_Format("./Game.dll", g_GameMemory.PermanentArena);
        Path tempDllPath = Path_Format("./Game_Temp.dll", g_GameMemory.PermanentArena);

        Marker marker = Arena_Marker(g_GameMemory.FrameArena);
        const char* sourceDllPathCStr = Str_ToCStr(sourceDllPath.Path);
        const char* tempDllPathCStr = Str_ToCStr(tempDllPath.Path);

        s_GameCode = {};
        s_GameCode.SourceDllPath = sourceDllPath;
        s_GameCode.TempDllPath = tempDllPath;
        s_GameCode.GameUpdate = GameUpdateStub;
        Win32LoadGameCode(sourceDllPathCStr, tempDllPathCStr, &s_GameCode);

        Arena_Free(g_GameMemory.FrameArena, marker);
    }

    s_GameCode.GameUpdate = Game_Update;

    SDL_Window* window = SDL_CreateWindow("Krisa", g_GameMemory.Config.WindowSize.x, g_GameMemory.Config.WindowSize.y, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui_ImplSDL3_InitForVulkan(window);

    g_GameMemory.ImGuiContext = ImGui::GetCurrentContext();

    Input_Init();
    World_Init(&g_GameMemory);
    Physics_Init(&s_PageAllocator);
    Assets_Init(&g_GameMemory);
    Renderer_Init(window);
    Assets_LoadAssets();
    Navigation_Init(&g_GameMemory);
    AI_Init(&g_GameMemory);
    Editor_Init(&g_GameMemory);

    World* world = (World*)g_GameMemory.World;

    // Initial World Loading
    {   
        u32 count = 0;
        WorldInfo* worlds = World_ListAllWorlds(g_GameMemory.FrameArena, &count);

        if (count > 0)
        {
            WorldCommand command{};
            command.Type = WorldCommand_Load;
            command.Load.Target = worlds[0].Id;
            World_SubmitCommand(command);
        }
        else
        {
            world->Info.Id = 0x1234ABCD;
            world->Info.Name = Str_FromCStr("Default");
        }
    }

    // Hardcoded Camera Init
    {
        Camera* camera = ALLOC(g_GameMemory.PermanentArena, Camera, 1);
        *camera = Camera{};
        camera->Position = glm::vec3(-3, 5, -9);
        camera->Orientation = glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0))
            * glm::angleAxis(glm::radians(-45.0f), glm::vec3(1, 0, 0));
        camera->FovDegrees = 60.0f;
        
        g_GameMemory.Camera = camera;
    }

    // Hardcoded Navigation Set Up
    /*
    {
        NavigationSettings* settings = (NavigationSettings*)g_GameMemory.NavigationSettings;

        NavMesh* navMesh = Navigation_BuildNavMesh(g_GameMemory.SceneRoot, settings);

        navMesh->PolyMeshDetailMesh = {};
        navMesh->PolyMeshDetailMesh.IndexCount = navMesh->PolyMeshDetail->ntris * 3;
        navMesh->PolyMeshDetailMesh.VertexCount = navMesh->PolyMeshDetail->nverts;

        VertexIndex* indices = ALLOC(g_GameMemory.FrameArena, VertexIndex, navMesh->PolyMeshDetailMesh.IndexCount);
        GeometryVertex* geometry = ALLOC(g_GameMemory.FrameArena, GeometryVertex, navMesh->PolyMeshDetailMesh.VertexCount);

        i32 verticesProcessed = 0;
        i32 indicesProcessed = 0;

        // NOTE(yarik): RecastDemo/Source/RecastDebugDraw.cpp: line 970
        for (i32 i = 0; i < navMesh->PolyMeshDetail->nmeshes; i++)
        {
            u32* rcMesh = &navMesh->PolyMeshDetail->meshes[i * 4];
            u32 bverts = rcMesh[0]; // NOTE(yarik): I have no fucking idea what 'b' prefix means... 'buffer' maybe???
            u32 btris = rcMesh[2];
            u32 vertsCount = rcMesh[1];
            i32 trisCount = (i32)rcMesh[3];
            f32* meshVertices = &navMesh->PolyMeshDetail->verts[bverts * 3];
            u8* meshTriangles = &navMesh->PolyMeshDetail->tris[btris * 4];

            for (i32 i = 0; i < vertsCount; i++)
            {
                geometry[verticesProcessed + i].Position = *(glm::vec3*)&meshVertices[i * 3];
                geometry[verticesProcessed + i].Normal = {};
                geometry[verticesProcessed + i].UV = glm::vec2(0.0f, 1.0f);
            }

            i32 indicesOffset = verticesProcessed;
            verticesProcessed += vertsCount;

            for (i32 j = 0; j < trisCount; j++)
            {
                u8* triangle = &meshTriangles[j * 4];

                indices[indicesProcessed + j * 3 + 0] = triangle[0] + indicesOffset;
                indices[indicesProcessed + j * 3 + 1] = triangle[1] + indicesOffset;
                indices[indicesProcessed + j * 3 + 2] = triangle[2] + indicesOffset;
            }

            u64 indicesCount = trisCount * 3;
            indicesProcessed += indicesCount;
        }

        // NOTE(yarik): Vertex Normals
        i32 trianglesCount = navMesh->PolyMeshDetail->ntris;
        for (i32 i = 0; i < trianglesCount; i++)
        {
            GeometryVertex* v0 = &geometry[indices[i * 3 + 0]];
            GeometryVertex* v1 = &geometry[indices[i * 3 + 1]];
            GeometryVertex* v2 = &geometry[indices[i * 3 + 2]];

            glm::vec3 edge0 = v1->Position - v0->Position;
            glm::vec3 edge1 = v2->Position - v0->Position;
            glm::vec3 normal = glm::cross(edge0, edge1);
            normal = glm::normalize(normal);

            v0->Normal = normal;
            v1->Normal = normal;
            v2->Normal = normal;
        }

        Assert(indicesProcessed == navMesh->PolyMeshDetailMesh.IndexCount);
        Assert(verticesProcessed == navMesh->PolyMeshDetailMesh.VertexCount);

        Renderer_UploadMesh(&navMesh->PolyMeshDetailMesh, geometry, navMesh->PolyMeshDetailMesh.VertexCount, indices, navMesh->PolyMeshDetailMesh.IndexCount);

        g_GameMemory.NavMesh = navMesh;
    }
    */

    s_IsRunning = true;
    
    // Main Loop
    while (s_IsRunning)
    {
        std::chrono::duration frameStartTime = std::chrono::steady_clock::now().time_since_epoch();
        Marker frameStart = Arena_Marker(g_GameMemory.FrameArena);

        // Game Code Hot-Reload
        {
            Marker marker = Arena_Marker(g_GameMemory.FrameArena);
                
            const char* sourceDllPathCStr = Str_ToCStr(s_GameCode.SourceDllPath.Path);
            const char* tempDllPathCStr = Str_ToCStr(s_GameCode.TempDllPath.Path);

            FILETIME dllWriteTime = s_GameCode.DllLastWriteTime;
            FILETIME newDllWriteTime = Win32GetLastWriteTime(sourceDllPathCStr);
            if (CompareFileTime(&newDllWriteTime, &dllWriteTime) != 0)
            {
                Win32UnloadGameCode(&s_GameCode);

                u32 loadTryIndex;
                for (loadTryIndex = 0;
                    !s_GameCode.DllHandle && (loadTryIndex < 20);
                    ++loadTryIndex)
                {
                    Win32LoadGameCode(sourceDllPathCStr, tempDllPathCStr, &s_GameCode);
                    Sleep(100);
                }
                SDL_Log("FUCKING FINALLY: %d", loadTryIndex);
            }

            Arena_Free(g_GameMemory.FrameArena, marker);
        }

        Camera* camera = (Camera*)g_GameMemory.Camera;
        Input_BeginFrame(camera->Viewport.Min);

        Editor* editor = (Editor*)g_GameMemory.Editor;

        SDL_Event event;
        while (SDL_PollEvent(&event))
        {
            switch (event.type)
            {
                case SDL_EVENT_QUIT:
                {
                    SDL_Log("Quit requested");
                    s_IsRunning = false;
                } break;
            }
            ImGui_ImplSDL3_ProcessEvent(&event);
            
            bool imGuiAllowedToCaptureMouse = io.WantCaptureMouse && !editor->PassthroughMouseInput;
            bool imGuiAllowedToCaptureKeyboard = io.WantCaptureKeyboard && !editor->PassthroughKeyboardInput;
            Input_ProcessEvent(&event, imGuiAllowedToCaptureMouse, imGuiAllowedToCaptureKeyboard);
        }

        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        
        if (world->EditorMode == EditorMode_Play)
        {
            s_GameCode.GameUpdate(&g_GameMemory);

            // NOTE(yarik): Update AI
            {
                EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
                while (Entity_IteratorNext(&iterator))
                {
                    Entity* entity = Entity_Get(iterator.Current);

                    if (entity->AI.IsActive)
                    {
                        Assert(entity->AI.BehaviourTree.TemplateId != 0 && "Invalid Behaviour Tree");

                        AITreeResult result = AI_Tree_Evaluate(entity->Handle, &entity->AI.BehaviourTree);
                        if (result == AITreeResult_ResetTree)
                        {
                            AI_Tree_Reset(&entity->AI.BehaviourTree); 
                        }
                    }
                }
            }

            Physics_Update(g_GameMemory.DeltaTime);
        }

        // Reset viewport to fullscreen 
        {
            Camera* camera = (Camera*)g_GameMemory.Camera;
            camera->RenderTarget = nullptr;

            camera->Viewport.Min = glm::vec2(0, 0);
            i32 width, height;
            SDL_GetWindowSize(window, &width, &height); 
            camera->Viewport.Max = glm::vec2(width, height);
        }
         
        Editor_Update(&g_GameMemory);
        
        Debug_Line(glm::vec3(0,-1,0), glm::vec3(0,1,0));
        
        EnqueueEntityDraw(world->Root);

        // NOTE(yarik): Render Navigation stuff
        {
            if (g_GameMemory.NavMesh)
            {
                NavMesh* navMesh = (NavMesh*)g_GameMemory.NavMesh;
                Assets* assets = (Assets*)g_GameMemory.Assets;

                if (navMesh->DrawBigMesh)
                {
                    RenderPacket packet = RenderPacket{};
                    packet.Mesh = &navMesh->BigMesh;
                    packet.Material = &Assets_Get(assets->Engine.Materials.GreenTransparent, AssetType_Material)->Material;
                    packet.EntityHandle = ENTITY_NIL_HANDLE;
                    packet.Transform = glm::identity<glm::mat4x4>();

                    Renderer_EnqueueDraw(&packet, 1, RenderStage_Transparent);
                }

                if (navMesh->DrawPolyMeshDetail)
                {
                    RenderPacket packet = RenderPacket{};
                    packet.Mesh = &navMesh->PolyMeshDetailMesh;
                    packet.Material = &Assets_Get(assets->Engine.Materials.BlueTransparent, AssetType_Material)->Material;
                    packet.EntityHandle = ENTITY_NIL_HANDLE;
                    packet.Transform = glm::identity<glm::mat4x4>();

                    Renderer_EnqueueDraw(&packet, 1, RenderStage_Transparent);
                }
            }
        }

        Renderer_RenderFrame(camera);

        f32 deltaTime = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch() - frameStartTime).count();
        g_GameMemory.UnscaledDeltaTime = deltaTime >= 1.0f ? 0.01666f : deltaTime;
        g_GameMemory.DeltaTime = g_GameMemory.UnscaledDeltaTime * g_GameMemory.TimeScale;

        World_HandleDeferredCommand();

        Arena_Free(g_GameMemory.FrameArena, frameStart);

        if (g_GameMemory.RebootRequested)
        {
            Path binPath = Path_Format(SDL_GetBasePath());
            binPath = Path_Append(binPath, Path_Format(BIN_NAME));

            const char* args[2]{};
            args[0] = (const char*)Str_ToCStr(binPath.Path, g_GameMemory.PermanentArena);
            args[1] = nullptr;

            SDL_CreateProcess(args, false);
            break;
        }
    }

    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    Win32UnloadGameCode(&s_GameCode);

    SDL_DestroyWindow(window);

    SDL_Quit();

    Page_DisposeAllocator(&s_PageAllocator);

    return 0;
}