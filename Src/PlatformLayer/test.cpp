#include "test.h"

#include <SDL3/SDL.h>
#include <chrono>

#include "Entity.h"
#include "Rendering.h"
#include "Physics.h"
#include "Assets.h"
#include "Input.h"
#include "Navigation.h"
#include "Debug.h"
#include "DetourNavMeshQuery.h"

static Memory::Page PageAllocator;

static bool _isRunning;
static GameCode _gameCode;
GameMemory _gameMemory;//TODO(nashik): rename to g_GameMemory

extern Assets s_Assets;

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

void FillRenderPackets(EntityId entityId, RenderPacket* outPackets, u64 packetsCapacity, u64* outPacketsCount)
{
    Entity* entity = Entity_Get(entityId);

    if (entity->Enabled)
    {
        if (entity->ModelId)
        {
            Model* model = &Assets_Get(entity->ModelId, AssetType_Model)->Model;
            Assert((*outPacketsCount) + model->MeshesCount <= packetsCapacity);
     
            for (i32 i = 0;
                i < model->MeshesCount;
                i++)
            {
                Mesh* mesh = &Assets_Get(model->Meshes[i], AssetType_Mesh)->Mesh;
                Material* material = &Assets_Get(entity->MaterialsIds[i], AssetType_Material)->Material;

                outPackets[*outPacketsCount] = {};
                outPackets[*outPacketsCount].Mesh = mesh;
                outPackets[*outPacketsCount].Material = ((Debug*)_gameMemory.Debug)->SelectedEntity == entityId
                    ? &Assets_Get(0, AssetType_Material)->Material
                    : material;
                outPackets[*outPacketsCount].EntityId = entityId;
                outPackets[*outPacketsCount].Transform = Entity_Get(entityId)->WorldTRS;
                (*outPacketsCount)++;
            }
        }

        if (entity->FirstChild)
        {
            FillRenderPackets(entity->FirstChild, outPackets, packetsCapacity, outPacketsCount);
        }
    }

    if (entity->NextSibling)
    {
        FillRenderPackets(entity->NextSibling, outPackets, packetsCapacity, outPacketsCount);
    }
}

void Game_Update(GameMemory* gameMemory)
{
    Entities* entities = (Entities*)gameMemory->Entities;
    Input* input = (Input*)gameMemory->Input;

    u32 index = 1;
    u32 updated = 0;
    while (updated < entities->EntitiesCount)
    {
        Entity* entity = Entity_Get(index);
        if (entities->UsedEntities[index++]) updated++;
        else continue;

        switch (entity->Type)
        {
            case EntityType_Player:
            {
                Debug* debug = (Debug*)_gameMemory.Debug;

                Entity* player = entity;

                if (!player->ControllingSomeone && debug->ControlPlayer)
                {
                    f32 speed = 500.0f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(player->FirstChild, velocity * gameMemory->DeltaTimeSeconds);

                    if (input->Keys[KEYCODE_F].Pressed)
                    {
                        u32 targetIndex = 1;
                        u32 targetUpdated = 1;
                        while (targetUpdated < entities->EntitiesCount)
                        {
                            Entity* target = Entity_Get(targetIndex);
                            if (entities->UsedEntities[targetIndex++]) targetUpdated++;
                            else continue;

                            glm::vec3 playerPos = Entity_GetWorldTransform(player->FirstChild)[3];
                            glm::vec3 targetPos = Entity_GetWorldTransform(target->FirstChild)[3];
                            f32 distance = glm::length(targetPos - playerPos);

                            if (target->Type == EntityType_Scientist
                                && target->Alive
                                && distance <= 1.0f)
                            {
                                target->AI.IsActive = false;
                                target->Infested = true;
                                
                                player->Enabled = false;
                                player->ControllingSomeone = true;
                                
                                Physics_SetVelocity(player->FirstChild, glm::vec3(0.0f, 0.0f, 0.0f));
                                break;
                            }
                        }
                    }
                }
            }; break;
            
            case EntityType_Scientist:
            {
                Debug* debug = (Debug*)_gameMemory.Debug;

                Entity* scientist = entity;
                
                if (scientist->Infested && debug->ControlPlayer)
                {
                    f32 speed = 500.0f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(scientist->FirstChild, velocity * gameMemory->DeltaTimeSeconds);

                    if (input->Keys[KEYCODE_F].Pressed)
                    {
                        u32 targetIndex = 1;
                        u32 targetUpdated = 1;
                        while (targetUpdated < entities->EntitiesCount)
                        {
                            Entity* player = Entity_Get(targetIndex);
                            if (entities->UsedEntities[targetIndex++]) targetUpdated++;
                            else continue;

                            if (player->Type == EntityType_Player)
                            {
                                scientist->Alive = false;
                                scientist->Infested = false;

                                rp3d::RigidBody* scientistRigidBody = (rp3d::RigidBody*)Entity_Get(scientist->FirstChild)->Rigidbody;
                                if (scientistRigidBody)
                                {
                                    scientistRigidBody->setType(rp3d::BodyType::DYNAMIC);
                                    Physics_SetVelocity(scientist->FirstChild, glm::vec3(5.0f, 7.5f, -3.5f));
                                }

                                player->Enabled = true;
                                player->ControllingSomeone = false;
                                if (Entity_Get(player->FirstChild)->Rigidbody)
                                {
                                    glm::mat4x4 scientistTRS = Entity_GetWorldTransform(scientist->FirstChild);
                                    scientistTRS[3] += glm::vec4(0.01f, 0.0f, 0.0f, 0.0f);
                                    Entity_SetWorldTransform(player->FirstChild, &scientistTRS);
                                }

                                break;
                            }
                        }
                    }
                }
                else if(scientist->Id == debug->SelectedEntity
                        && !scientist->AI.IsActive
                        && debug->ControlAI)
                {
                    f32 speed = 500.0f;
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * speed;
                    Physics_SetVelocity(scientist->FirstChild, velocity * gameMemory->DeltaTimeSeconds);
                }
            }; break;

            default: break;
        }
    }
}

int main(int argc, char* argv[])
{
    Memory::Page_InitInPlace(&PageAllocator, GiB(8), MiB(512));
    Memory::Allocator backingAllocator = Memory::Allocator{};
    backingAllocator.Type = Memory::AllocatorType::Page;
    backingAllocator.Page = &PageAllocator;

    _gameMemory = {};
    _gameMemory.PermanentArena = Memory::Arena_InitAllocator(backingAllocator, MiB(256), Memory::AllocatorFlags::AllowChaining);
    _gameMemory.FrameArena = Memory::Arena_InitAllocator(backingAllocator, MiB(32), Memory::AllocatorFlags::None);
    _gameMemory.PlatformApi = {};
    _gameMemory.PlatformApi.PlaceholderFunction = SayHelloFromPlatformLayer;

    // Load Game Code
    {
        UniIO::Path sourceDllPath = UniIO::Path_Format(Str_FromCStr("./Game.dll"), _gameMemory.PermanentArena);
        UniIO::Path tempDllPath = UniIO::Path_Format(Str_FromCStr("./Game_Temp.dll"), _gameMemory.PermanentArena);

        Memory::Marker marker = Memory::Arena_Marker(_gameMemory.FrameArena);
        const char* sourceDllPathCStr = Str_ToCStr(sourceDllPath.Path, _gameMemory.FrameArena);
        const char* tempDllPathCStr = Str_ToCStr(tempDllPath.Path, _gameMemory.FrameArena);

        _gameCode = {};
        _gameCode.SourceDllPath = sourceDllPath;
        _gameCode.TempDllPath = tempDllPath;
        _gameCode.GameUpdate = GameUpdateStub;
        Win32LoadGameCode(sourceDllPathCStr, tempDllPathCStr, &_gameCode);

        Memory::Arena_Free(_gameMemory.FrameArena, marker);
    }

    _gameCode.GameUpdate = Game_Update;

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

    _gameMemory.ImGuiContext = ImGui::GetCurrentContext();

    Input_Init();
    Entities_Init(&_gameMemory);
    Physics_Init(&PageAllocator);
    Renderer_Init(window);
    Navigation_Init(&_gameMemory);
    AI_Init(&_gameMemory);
    Assets_Init(_gameMemory.FrameArena, _gameMemory.PermanentArena);
    Debug_Init(&_gameMemory);

    UniIO::Path scenePath = UniIO::Path_Format(Str_FromCStr("./Assets/level.glb"), _gameMemory.PermanentArena);
    Entity* sceneRoot = LoadScene(scenePath, "Level", EntityType_Geometry, _gameMemory.FrameArena, _gameMemory.PermanentArena);

    //Wall Colliders
    {
        EntityId wall = Entity_Get(Str_FromCStr("Walls"))->FirstChild;

        while (wall != 0)
        {
            Entity* entity = Entity_Get(wall);

            Physics_AddRigidbody(wall, rp3d::BodyType::STATIC);
            if (entity->Rigidbody == nullptr) SDL_Log(Str_ToCStr(entity->Name, _gameMemory.FrameArena));

            wall = entity->NextSibling;
        }
    }

    // NOTE(yarik): AI Template Creation
    BehaviourTreeTemplate* wanderingAiTemplate;
    {
        wanderingAiTemplate = AI_TreeTemplate_Create();
        AINode* sequence = AI_TreeTemplate_AddNode(wanderingAiTemplate, AINodeType_Sequence);
        AINode* wander = AI_TreeTemplate_AddNode(wanderingAiTemplate, AINodeType_Wander);
        AINode* idle = AI_TreeTemplate_AddNode(wanderingAiTemplate, AINodeType_Idle);

        AI_TreeTemplate_ParentNode(wanderingAiTemplate, AI_ROOT_NODE_INDEX, sequence->Index);

        AI_TreeTemplate_ParentNode(wanderingAiTemplate, sequence->Index, wander->Index);
        wander->Wander.Speed = 200.0f;
        wander->Wander.DistanceThreshold = 0.05f;

        AI_TreeTemplate_ParentNode(wanderingAiTemplate, sequence->Index, idle->Index);
        idle->Idle.IdleDuration = 7.5f;
    }

    UniIO::Path scientistPath = UniIO::Path_Format(Str_FromCStr("./Assets/Scientist.glb"), _gameMemory.PermanentArena);

    glm::vec3 start = glm::vec3(-8, 0, 0);
    for (u32 i = 0; i < 5; i++)
    {
        Entity* scientist = LoadScene(scientistPath, "Scientist", EntityType_Scientist, _gameMemory.FrameArena, _gameMemory.PermanentArena);
        scientist->Transform.Position = start + (f32)i * glm::vec3(0, 0, 0.25f);
        Physics_AddRigidbody(scientist->FirstChild, rp3d::BodyType::KINEMATIC);

        scientist->Alive = true;

        scientist->AI.BehaviourTree = AI_Tree_Instantiate(wanderingAiTemplate);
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

    Entity* player = LoadScene(scientistPath, "Player", EntityType_Player, _gameMemory.FrameArena, _gameMemory.PermanentArena);
    player->Transform.Position = glm::vec3(0.5f, 0.0f, 2.0f);
    Entity_Get(player->FirstChild)->MaterialsIds[0] = s_Assets.GreenMaterial;
    player->Alive = true;

    Physics_AddRigidbody(player->FirstChild, rp3d::BodyType::KINEMATIC);
    
    Entity* target = Entity_Add(EntityType_Target);
    target->Name = Str_FromCStr("Target");
    target->Enabled = true;
    target->Transform.Position = glm::vec3(-6.8f, 0.0f, 1.3f);
    target->ModelId = Entity_Get(player->FirstChild)->ModelId;
    target->MaterialsCount = 1;
    target->MaterialsIds[0] = 0;
    
    {
        NavigationSettings* settings = (NavigationSettings*)_gameMemory.NavigationSettings;

        NavMesh* navMesh = Navigation_BuildNavMesh(sceneRoot->Id, settings);

        navMesh->PolyMeshDetailMesh = {};
        navMesh->PolyMeshDetailMesh.IndexCount = navMesh->PolyMeshDetail->ntris * 3;
        navMesh->PolyMeshDetailMesh.VertexCount = navMesh->PolyMeshDetail->nverts;

        VertexIndex* indices = (VertexIndex*)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(VertexIndex) * navMesh->PolyMeshDetailMesh.IndexCount);
        GeometryVertex* geometry = (GeometryVertex*)Memory::Arena_Alloc(_gameMemory.FrameArena, sizeof(GeometryVertex) * navMesh->PolyMeshDetailMesh.VertexCount);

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

        UploadMesh(&navMesh->PolyMeshDetailMesh, geometry, navMesh->PolyMeshDetailMesh.VertexCount, indices, navMesh->PolyMeshDetailMesh.IndexCount);

        _gameMemory.NavMesh = navMesh;
    }
    
    _isRunning = true;
    
    //Main Loop
    {
        while (_isRunning)
        {
            std::chrono::duration frameStartTime = std::chrono::steady_clock::now().time_since_epoch();
            Memory::Marker frameStart = Memory::Arena_Marker(_gameMemory.FrameArena);
            Entities* entities = (Entities*)_gameMemory.Entities;

            // Game Code Hot-Reload
            {
                Memory::Marker marker = Memory::Arena_Marker(_gameMemory.FrameArena);
                
                const char* sourceDllPathCStr = Str_ToCStr(_gameCode.SourceDllPath.Path, _gameMemory.FrameArena);
                const char* tempDllPathCStr = Str_ToCStr(_gameCode.TempDllPath.Path, _gameMemory.FrameArena);

                FILETIME dllWriteTime = _gameCode.DllLastWriteTime;
                FILETIME newDllWriteTime = Win32GetLastWriteTime(sourceDllPathCStr);
                if (CompareFileTime(&newDllWriteTime, &dllWriteTime) != 0)
                {
                    Win32UnloadGameCode(&_gameCode);

                    u32 loadTryIndex;
                    for (loadTryIndex = 0;
                        !_gameCode.DllHandle && (loadTryIndex < 20);
                        ++loadTryIndex)
                    {
                        Win32LoadGameCode(sourceDllPathCStr, tempDllPathCStr, &_gameCode);
                        Sleep(100);
                    }
                    SDL_Log("FUCKING FINALLY: %d", loadTryIndex);
                }

                Memory::Arena_Free(_gameMemory.FrameArena, marker);
            }

            Input_BeginFrame();

            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                switch (event.type)
                {
                    case SDL_EVENT_QUIT:
                    {
                        SDL_Log("Quit requested.");
                        _isRunning = false;
                    } break;
                }
                ImGui_ImplSDL3_ProcessEvent(&event);
                ImGuiIO& io = ImGui::GetIO();
                Input_ProcessEvent(&event, io.WantCaptureMouse, io.WantCaptureKeyboard);
            }

            ImGui_ImplVulkan_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();

            _gameCode.GameUpdate(&_gameMemory);

            // NOTE(yarik): Update AI
            {
                u32 index = 1;
                u32 updated = 0;
                while (updated < entities->EntitiesCount)
                {
                    Entity* entity = Entity_Get(index);
                    if (entities->UsedEntities[index++]) updated++;
                    else continue;

                    if (entity->AI.IsActive)
                    {
                        Assert(entity->AI.BehaviourTree.TemplateId != 0 && "Invalid Behaviour Tree");

                        AITreeResult result = AI_Tree_Evaluate(entity->Id, &entity->AI.BehaviourTree);
                        if (result == AITreeResult_ResetTree)
                        {
                            AI_Tree_Reset(&entity->AI.BehaviourTree);
                        }
                    }
                }
            }

            // NOTE(yarik): Camera stuff
            glm::mat4 camera;
            {
                static glm::vec3 cameraPosition = glm::vec3(-3, 5, -9);
                static glm::quat cameraRotation =
                    glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0))
                    * glm::angleAxis(glm::radians(-45.0f), glm::vec3(1, 0, 0));

                ImGui::Begin("Camera");

                ImGui::DragFloat3("Position", (f32*)&cameraPosition, 0.1f);

                ImGui::End();

                f32 speed = 0.05f;

                Debug* debug = (Debug*)_gameMemory.Debug;
                if (debug->ControlCamera)
                {
                    Input* input = (Input*)_gameMemory.Input;
                    cameraPosition += (f32)input->Keys[KEYCODE_D].Down * glm::vec3(-speed, 0, 0);
                    cameraPosition += (f32)input->Keys[KEYCODE_A].Down * glm::vec3(speed, 0, 0);
                    cameraPosition += (f32)input->Keys[KEYCODE_W].Down * glm::vec3(0, 0, speed);
                    cameraPosition += (f32)input->Keys[KEYCODE_S].Down * glm::vec3(0, 0, -speed);
                    cameraPosition += (f32)input->Keys[KEYCODE_Q].Down * glm::vec3(0, -speed, 0);
                    cameraPosition += (f32)input->Keys[KEYCODE_E].Down * glm::vec3(0, speed, 0);
                }

                glm::mat4 translation = glm::translate(glm::mat4(1.0f), -cameraPosition);
                glm::mat4 rotation = glm::mat4_cast(glm::conjugate(cameraRotation));
                camera = rotation * translation;
            }

            Debug_Update(&_gameMemory);
     
            //Update Previous Transform
            {
                u32 index = 1;
                u32 updated = 0;
                while (updated < entities->EntitiesCount)
                {
                    Entity* entity = Entity_Get(index);
                    if (entities->UsedEntities[index++]) updated++;
                    else continue;

                    bool dirty = memcmp(&entity->Transform, &entity->PreviousTransform, sizeof(Transform));
                    if (!dirty) continue;

                    entity->WorldTRS = Entity_GetWorldTransform(entity->Id);
                    if (entity->Rigidbody != nullptr) Physics_Teleport(entity->Id, &entity->WorldTRS);
                }
            }

            Physics_Update(_gameMemory.DeltaTimeSeconds);

            ImGui::Render();

            static RenderPacket packets[MAX_DRAWN_ENTITIES];
            u64 packetsCount = 0;
            
            FillRenderPackets(entities->FirstTopLevelEntity, packets, MAX_DRAWN_ENTITIES, &packetsCount);

            // NOTE(yarik): Render Navigation stuff
            {
                if (_gameMemory.NavMesh)
                {
                    NavMesh* navMesh = (NavMesh*)_gameMemory.NavMesh;

                    if (navMesh->DrawBigMesh)
                    {
                        packets[packetsCount] = {};
                        packets[packetsCount].Mesh = &navMesh->BigMesh;
                        packets[packetsCount].Material = &Assets_Get(9, AssetType_Material)->Material;
                        packets[packetsCount].EntityId = 0;
                        packets[packetsCount].Transform = glm::identity<glm::mat4x4>();

                        packetsCount++;
                    }

                    if (navMesh->DrawPolyMeshDetail)
                    {
                        packets[packetsCount] = {};
                        packets[packetsCount].Mesh = &navMesh->PolyMeshDetailMesh;
                        packets[packetsCount].Material = &Assets_Get(8, AssetType_Material)->Material;
                        packets[packetsCount].EntityId = 0;
                        packets[packetsCount].Transform = glm::identity<glm::mat4x4>();

                        packetsCount++;
                    }
                }
            }
            
            RenderFrame(packets, packetsCount, camera);

            Memory::Arena_Free(_gameMemory.FrameArena, frameStart);
            
            f32 deltaTime = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch() - frameStartTime).count();
            _gameMemory.DeltaTimeSeconds = deltaTime >= 1.0f ? 0.01666f : deltaTime;
        }
    }

    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    Win32UnloadGameCode(&_gameCode);

    SDL_DestroyWindow(window);

    SDL_Quit();

    Memory::Page_DisposeAllocator(&PageAllocator);

    return 0;
}