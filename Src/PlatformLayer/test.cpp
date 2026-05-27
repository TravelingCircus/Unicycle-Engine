#include "test.h"

#include <SDL3/SDL.h>
#include <chrono>

#include "Entity.h"
#include "Rendering.h"
#include "Physics.h"
#include "Assets.h"
#include "Input.h"
#include "Scene.h"
#include "Navigation.h"
#include "Editor.h"
#include "DetourNavMeshQuery.h"

static Memory::Page s_PageAllocator;
static GameCode s_GameCode;
static bool s_IsRunning;

GameMemory g_GameMemory;

extern Assets g_Assets;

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
    Editor* editor = (Editor*)g_GameMemory.Editor;

    EntityIteratorFlags iteratorFlags = EntityIteratorFlags_Hierarchical_SkipDisabled;
    EntityIterator iterator = Entity_Iterator(EntityIteratorType_Hierarchical, iteratorFlags);
    while (Entity_IteratorNext(&iterator))
    {
        Entity* currentEntity = Entity_Get(iterator.Current);
        
        Assert(currentEntity->Enabled && "Sanity check");

        if (currentEntity->ModelId != ASSET_NIL_ID)
        {
            Model* model = &Assets_Get(currentEntity->ModelId, AssetType_Model)->Model;

            for (i32 i = 0; i < model->MeshCount; i++)
            {
                Mesh* mesh = &Assets_Get(model->Meshes[i], AssetType_Mesh)->Mesh;
                Material* material = &Assets_Get(currentEntity->MaterialsIds[i], AssetType_Material)->Material;

                RenderPacket packet = RenderPacket{};

                packet.Mesh = mesh;
                packet.Material = currentEntity->Handle == editor->SelectedEntity
                    ? &Assets_Get(g_Assets.Default.Materials.Default, AssetType_Material)->Material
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
    Entities* entities = (Entities*)gameMemory->Entities;
    Editor* editor = (Editor*)gameMemory->Editor;
    Input* input = (Input*)gameMemory->Input;

    EntityIterator entityIterator = Entity_Iterator(EntityIteratorType_Linear);
    while (Entity_IteratorNext(&entityIterator))
    {
        Entity* currentEntity = Entity_Get(entityIterator.Current);

        switch (currentEntity->Type)
        {
            case EntityType_Player:
            {
                Entity* player = currentEntity;

                if (!player->ControllingSomeone && editor->ControlPlayer)
                {
                    f32 speed = 1.5f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(player->Handle, velocity);

                    if (input->Keys[KEYCODE_F].Pressed)
                    {
                        EntityIterator targetIterator = Entity_Iterator(EntityIteratorType_Linear);
                        while (Entity_IteratorNext(&targetIterator))
                        {
                            Entity* target = Entity_Get(targetIterator.Current);

                            glm::vec3 playerPos = Entity_GetWorldTransform(player->Handle)[3];
                            glm::vec3 targetPos = Entity_GetWorldTransform(target->Handle)[3];
                            f32 distance = glm::length(targetPos - playerPos);

                            if (target->Type == EntityType_Scientist
                                && target->Alive
                                && distance <= 1.0f)
                            {
                                target->AI.IsActive = false;
                                target->Infested = true;
                                
                                player->Enabled = false;
                                player->ControllingSomeone = true;
                                
                                Physics_SetVelocity(player->Handle, glm::vec3(0.0f, 0.0f, 0.0f));
                                break;
                            }
                        }
                    }
                }
            }; break;
            
            case EntityType_Scientist:
            {
                Entity* scientist = currentEntity;
                
                if (scientist->Infested && editor->ControlPlayer)
                {
                    f32 speed = 1.4f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(scientist->Handle, velocity);

                    if (input->Keys[KEYCODE_F].Pressed)
                    {
                        EntityIterator playerIterator = Entity_Iterator(EntityIteratorType_Linear);
                        while (Entity_IteratorNext(&playerIterator)) // FIXME(nashik): this O(n^2) on what could potentially be a very large array. Just store the handle to the current player entity
                        {
                            Entity* player = Entity_Get(playerIterator.Current);

                            if (player->Type == EntityType_Player)
                            {
                                scientist->Alive = false;
                                scientist->Infested = false;

                                rp3d::RigidBody* scientistRigidBody = (rp3d::RigidBody*)scientist->Rigidbody;
                                if (scientistRigidBody)
                                {
                                    scientistRigidBody->setType(rp3d::BodyType::DYNAMIC);
                                    Physics_SetVelocity(scientist->Handle, glm::vec3(5.0f, 7.5f, -3.5f));
                                }

                                player->Enabled = true;
                                player->ControllingSomeone = false;
                                if (player->Rigidbody)
                                {
                                    glm::mat4x4 scientistTRS = Entity_GetWorldTransform(scientist->Handle);
                                    scientistTRS[3] += glm::vec4(0.1f, 0.0f, 0.0f, 0.0f);
                                    Entity_SetWorldTransform(player->Handle, &scientistTRS);
                                    Physics_Teleport(player->Handle, &scientistTRS);
                                }

                                break;
                            }
                        }
                    }
                }
                else if(scientist->Handle == editor->SelectedEntity
                        && !scientist->AI.IsActive
                        && editor->ControlAI)
                {
                    f32 speed = 1.4f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(scientist->Handle, velocity);
                }
            }; break;

            default: break;
        }
    }
}

int main(int argc, char* argv[])
{
    Memory::Page_InitInPlace(&s_PageAllocator, GiB(8), MiB(512));
    Memory::Allocator backingAllocator = Memory::Allocator{};
    backingAllocator.Type = Memory::AllocatorType::Page;
    backingAllocator.Page = &s_PageAllocator;

    g_GameMemory = {};
    g_GameMemory.PermanentArena = Memory::Arena_InitAllocator(backingAllocator, MiB(256), Memory::AllocatorFlags::AllowChaining);
    g_GameMemory.FrameArena = Memory::Arena_InitAllocator(backingAllocator, MiB(32), Memory::AllocatorFlags::None);

    g_GameMemory.TimeScale = 1.0f;

    g_GameMemory.PlatformApi = {};
    g_GameMemory.PlatformApi.PlaceholderFunction = SayHelloFromPlatformLayer;

    // Load Game Code
    {
        UniIO::Path sourceDllPath = UniIO::Path_Format("./Game.dll", g_GameMemory.PermanentArena);
        UniIO::Path tempDllPath = UniIO::Path_Format("./Game_Temp.dll", g_GameMemory.PermanentArena);

        Memory::Marker marker = Memory::Arena_Marker(g_GameMemory.FrameArena);
        const char* sourceDllPathCStr = Str_ToCStr(sourceDllPath.Path, g_GameMemory.FrameArena);
        const char* tempDllPathCStr = Str_ToCStr(tempDllPath.Path, g_GameMemory.FrameArena);

        s_GameCode = {};
        s_GameCode.SourceDllPath = sourceDllPath;
        s_GameCode.TempDllPath = tempDllPath;
        s_GameCode.GameUpdate = GameUpdateStub;
        Win32LoadGameCode(sourceDllPathCStr, tempDllPathCStr, &s_GameCode);

        Memory::Arena_Free(g_GameMemory.FrameArena, marker);
    }

    s_GameCode.GameUpdate = Game_Update;

    SDL_SetLogPriority(SDL_LOG_CATEGORY_RENDER, SDL_LOG_PRIORITY_VERBOSE);
    SDL_SetAppMetadata("Krisa", "v0.0.1", "com.circus.krisa");
    Assert(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_VIDEO) && "SDL failed to initialize!");

    SDL_Window* window = SDL_CreateWindow("Krisa", 1200, 800, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    ImGui_ImplSDL3_InitForVulkan(window);

    g_GameMemory.ImGuiContext = ImGui::GetCurrentContext();

    Input_Init();
    Entities_Init(&g_GameMemory);
    Physics_Init(&s_PageAllocator);
    Renderer_Init(window);
    Navigation_Init(&g_GameMemory);
    AI_Init(&g_GameMemory);
    Assets_Init(g_GameMemory.FrameArena, g_GameMemory.PermanentArena);
    Editor_Init(&g_GameMemory);

    // Hardcoded Camera Init
    {
        g_GameMemory.Camera = Memory::Arena_Alloc(g_GameMemory.PermanentArena, sizeof(Camera));
        Camera* camera = (Camera*)g_GameMemory.Camera;
        *camera = Camera{};
        camera->Position = glm::vec3(-3, 5, -9);
        camera->Orientation = glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0))
            * glm::angleAxis(glm::radians(-45.0f), glm::vec3(1, 0, 0));
        camera->FovDegrees = 60.0f;
    }

    UniIO::Path scenePath = UniIO::Path_Format("./Assets/level.glb", g_GameMemory.PermanentArena);
    Entity* scenePrefab = LoadModelAsPrefab(scenePath);
    Entity* sceneRoot = Prefab_Instantiate(scenePrefab->Handle);

    g_GameMemory.SceneRoot = sceneRoot->Handle;

    //Wall Colliders
    {
        EntityHandle wall = Entity_Get(Str_FromCStr("Walls"))->FirstChild;

        while (wall != 0)
        {
            Entity* entity = Entity_Get(wall);

            Physics_AddRigidbody(wall, rp3d::BodyType::STATIC);

            wall = entity->NextSibling;
        }
    }

    UniIO::Path scientistPath = UniIO::Path_Format("./Assets/Scientist.glb", g_GameMemory.PermanentArena);
    Entity* scientistPrefab = LoadModelAsPrefab(scientistPath);
    scientistPrefab->Type = EntityType_Scientist;

    AI* ai = (AI*)g_GameMemory.AI;
    glm::vec3 start = glm::vec3(-8, 0, 0);
    for (u32 i = 0; i < 5 && ai->TemplateList != nullptr; i++)
    {
        Entity* scientist = Prefab_Instantiate(scientistPrefab->Handle);
        scientist->Transform.Position = start + (f32)i * glm::vec3(0, 0, 0.25f);
        Physics_AddRigidbody(scientist->Handle, rp3d::BodyType::KINEMATIC);

        scientist->Alive = true;

        scientist->AI.BehaviourTree = AI_Tree_Instantiate(ai->TemplateList);
        scientist->AI.IsActive = true;
            
        scientist->AI.Waypoints[0] = glm::vec3(3.2f, 0.0f, 2.8f);
        scientist->AI.Waypoints[1] = glm::vec3(3.2f, 0.0f, 0.9f);
        scientist->AI.Waypoints[2] = glm::vec3(-0.2f, 0.0f, 3.0f);
        scientist->AI.Waypoints[3] = glm::vec3(-9.4f, 0.0f, 1.8f);
        scientist->AI.Waypoints[4] = glm::vec3(-9.4f, 0.0f, 0.4f);
        scientist->AI.Waypoints[5] = glm::vec3(-12.6f, 0.0f, 2.6f);
        scientist->AI.Waypoints[6] = glm::vec3(-12.6f, 0.0f, 1.2f);
        scientist->AI.Waypoints[7] = glm::vec3(-12.6f, 0.0f, -0.2f);
        scientist->AI.WaypointsCount = 8;
    }

    Entity* playerPrefab = LoadModelAsPrefab(scientistPath);
    playerPrefab->Type = EntityType_Player;
    playerPrefab->Name = Str_FromCStr("Player");
    Entity* player = Prefab_Instantiate(playerPrefab->Handle);
    player->Transform.Position = glm::vec3(0.5f, 0.0f, 2.0f);
    player->MaterialsIds[0] = g_Assets.Default.Materials.GreenTransparent;
    player->Alive = true;

    Physics_AddRigidbody(player->Handle, rp3d::BodyType::KINEMATIC);
    
    Entity* target = Entity_Add(EntityType_Target);
    target->Name = Str_FromCStr("Target");
    target->Enabled = true;
    target->Transform.Position = glm::vec3(-6.8f, 0.0f, 1.3f);
    target->ModelId = player->ModelId;
    target->MaterialsCount = 1;
    target->MaterialsIds[0] = 0;

    // Hardcoded Navigation Set Up
    {
        NavigationSettings* settings = (NavigationSettings*)g_GameMemory.NavigationSettings;

        NavMesh* navMesh = Navigation_BuildNavMesh(g_GameMemory.SceneRoot, settings);

        navMesh->PolyMeshDetailMesh = {};
        navMesh->PolyMeshDetailMesh.IndexCount = navMesh->PolyMeshDetail->ntris * 3;
        navMesh->PolyMeshDetailMesh.VertexCount = navMesh->PolyMeshDetail->nverts;

        VertexIndex* indices = (VertexIndex*)Memory::Arena_Alloc(g_GameMemory.FrameArena, sizeof(VertexIndex) * navMesh->PolyMeshDetailMesh.IndexCount);
        GeometryVertex* geometry = (GeometryVertex*)Memory::Arena_Alloc(g_GameMemory.FrameArena, sizeof(GeometryVertex) * navMesh->PolyMeshDetailMesh.VertexCount);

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
    
    s_IsRunning = true;
    
    //Main Loop
    {
        while (s_IsRunning)
        {
            std::chrono::duration frameStartTime = std::chrono::steady_clock::now().time_since_epoch();
            Memory::Marker frameStart = Memory::Arena_Marker(g_GameMemory.FrameArena);
            Entities* entities = (Entities*)g_GameMemory.Entities;

            // Game Code Hot-Reload
            {
                Memory::Marker marker = Memory::Arena_Marker(g_GameMemory.FrameArena);
                
                const char* sourceDllPathCStr = Str_ToCStr(s_GameCode.SourceDllPath.Path, g_GameMemory.FrameArena);
                const char* tempDllPathCStr = Str_ToCStr(s_GameCode.TempDllPath.Path, g_GameMemory.FrameArena);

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

                Memory::Arena_Free(g_GameMemory.FrameArena, marker);
            }

            Camera* camera = (Camera*)g_GameMemory.Camera;
            Input_BeginFrame(camera->Viewport.Min);

            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                switch (event.type)
                {
                    case SDL_EVENT_QUIT:
                    {
                        SDL_Log("Quit requested.");
                        s_IsRunning = false;
                    } break;
                }
                ImGui_ImplSDL3_ProcessEvent(&event);
                ImGuiIO& io = ImGui::GetIO();
                Input_ProcessEvent(&event, io.WantCaptureMouse && !((Editor*)g_GameMemory.Editor)->PassthroughInput, io.WantCaptureKeyboard && !((Editor*)g_GameMemory.Editor)->PassthroughInput);
            }

            ImGui_ImplVulkan_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();

            if (((Editor*)g_GameMemory.Editor)->PlayMode)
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

            EnqueueEntityDraw(entities->Root);

            // NOTE(yarik): Render Navigation stuff
            {
                if (g_GameMemory.NavMesh)
                {
                    NavMesh* navMesh = (NavMesh*)g_GameMemory.NavMesh;

                    if (navMesh->DrawBigMesh)
                    {
                        RenderPacket packet = RenderPacket{};
                        packet.Mesh = &navMesh->BigMesh;
                        packet.Material = &Assets_Get(g_Assets.Default.Materials.GreenTransparent, AssetType_Material)->Material;
                        packet.EntityHandle = ENTITY_NIL_HANDLE;
                        packet.Transform = glm::identity<glm::mat4x4>();

                        Renderer_EnqueueDraw(&packet, 1, RenderStage_Transparent);
                    }

                    if (navMesh->DrawPolyMeshDetail)
                    {
                        RenderPacket packet = RenderPacket{};
                        packet.Mesh = &navMesh->PolyMeshDetailMesh;
                        packet.Material = &Assets_Get(g_Assets.Default.Materials.BlueTransparent, AssetType_Material)->Material;
                        packet.EntityHandle = ENTITY_NIL_HANDLE;
                        packet.Transform = glm::identity<glm::mat4x4>();

                        Renderer_EnqueueDraw(&packet, 1, RenderStage_Transparent);
                    }
                }
            }
            
            Renderer_RenderFrame((Camera*)g_GameMemory.Camera);

            f32 deltaTime = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch() - frameStartTime).count();
            g_GameMemory.UnscaledDeltaTime = deltaTime >= 1.0f ? 0.01666f : deltaTime;
            g_GameMemory.DeltaTime = g_GameMemory.UnscaledDeltaTime * g_GameMemory.TimeScale;

            SceneManager_HandleDeferredCommand();

            Memory::Arena_Free(g_GameMemory.FrameArena, frameStart);
        }
    }

    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    Win32UnloadGameCode(&s_GameCode);

    SDL_DestroyWindow(window);

    SDL_Quit();

    Memory::Page_DisposeAllocator(&s_PageAllocator);

    return 0;
}