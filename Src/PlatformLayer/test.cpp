#include "test.h"
#include <SDL3/SDL.h>
#include "Entity.h"
#include "Rendering.h"
#include "Assets.h"
#include "Input.h"
#include "Navigation.h"
#include "Debug.h"
#include "DetourNavMeshQuery.h"

static Memory::Page PageAllocator;

static bool _isRunning;
static GameCode _gameCode;
GameMemory _gameMemory;//TODO(nashik): rename to g_GameMemory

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
                outPackets[*outPacketsCount].Transform = Entity_GetGlobalTransform(entityId);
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

int main(int argc, char* argv[])
{
    Memory::Page_InitInPlace(&PageAllocator, GiB(8), MiB(512));
    Memory::Allocator backingAllocator = Memory::Allocator{};
    backingAllocator.Type = Memory::AllocatorType::Page;
    backingAllocator.Page = &PageAllocator;

    _gameMemory = {};
    _gameMemory.PermanentArena = Memory::Arena_InitAllocator(backingAllocator, MiB(256), Memory::AllocatorFlags::AllowChaining);
    _gameMemory.FrameArena = Memory::Arena_InitAllocator(backingAllocator, MiB(16), Memory::AllocatorFlags::None);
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

    _gameMemory.Debug = (Debug*)Memory::Arena_Alloc(_gameMemory.PermanentArena, sizeof(Debug));
    _gameMemory.ImGuiContext = ImGui::GetCurrentContext();

    Input_Init();
    Entities_Init(&_gameMemory);
    Renderer_Init(window);
    Navigation_Init(&_gameMemory);

    Assets_Init(_gameMemory.FrameArena, _gameMemory.PermanentArena);

    UniIO::Path scenePath = UniIO::Path_Format(Str_FromCStr("./Assets/level.glb"), _gameMemory.PermanentArena);
    Entity* sceneRoot = LoadScene(scenePath, "Level", EntityType_Geometry, _gameMemory.FrameArena, _gameMemory.PermanentArena);

    UniIO::Path playerPath = UniIO::Path_Format(Str_FromCStr("./Assets/Scientist.glb"), _gameMemory.PermanentArena);
    Entity* player = LoadScene(playerPath, "Player", EntityType_Player, _gameMemory.FrameArena, _gameMemory.PermanentArena);
    player->Position = glm::vec3(0.5f, 0.0f, 2.0f);

    Entity* target = Entity_Add(EntityType_Target);
    target->Name = Str_FromCStr("Target");
    target->Enabled = true;
    target->Position = glm::vec3(-6.8f, 0.0f, 1.3f);
    target->ModelId = Entity_Get(player->FirstChild)->ModelId;
    target->MaterialsCount = 1;
    target->MaterialsIds[0] = 0;
    
    {
        NavigationSettings* settings = (NavigationSettings*)_gameMemory.NavigationSettings;

        NavMesh* navMesh = Navigation_BuildNavMesh(sceneRoot->Id, settings);
        navMesh->DrawPolyMeshDetail = true;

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

    float straightPath[256 * 3];
    unsigned char straightFlags[256];
    dtPolyRef straightPolys[256];
    int straightCount;
    {
        NavMesh* navMesh = (NavMesh*)_gameMemory.NavMesh;

        float* playerWorldPosition = (float*)(&Entity_GetGlobalTransform(player->Id)[3]);
        float* targetWorldPosition = (float*)(&Entity_GetGlobalTransform(target->Id)[3]);

        dtQueryFilter filter = {};
        filter.setIncludeFlags(0xffff);
        filter.setExcludeFlags(0);

        float searchBox[3] = { 2, 4, 2 };

        dtPolyRef playerPoly;
        float playerNearest[3];
        navMesh->NavMeshQuery->findNearestPoly(playerWorldPosition, searchBox, &filter, &playerPoly, playerNearest);
        
        dtPolyRef targetPoly;
        float targetNearest[3];
        navMesh->NavMeshQuery->findNearestPoly(targetWorldPosition, searchBox, &filter, &targetPoly, targetNearest);

        dtPolyRef polyPath[256];
        i32 pathCount;
        navMesh->NavMeshQuery->findPath(playerPoly, targetPoly, playerNearest, targetNearest, &filter, polyPath, &pathCount, 256);

        navMesh->NavMeshQuery->findStraightPath(
            playerNearest, targetNearest,
            polyPath, pathCount,
            straightPath,
            straightFlags,
            straightPolys,
            &straightCount,
            256);
    }

    _isRunning = true;
    
    //Main Loop
    {
        while (_isRunning)
        {
            Memory::Marker frameStart = Memory::Arena_Marker(_gameMemory.FrameArena);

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

            static glm::vec3 cameraPosition = glm::vec3(-3,5,-9);
            static glm::quat cameraRotation = 
                  glm::angleAxis(glm::radians(180.0f), glm::vec3(0, 1, 0))
                * glm::angleAxis(glm::radians(-45.0f), glm::vec3(1, 0, 0));
            
            ImGui::Begin("Camera");
            
            ImGui::DragFloat3("Position", (f32*)&cameraPosition, 0.1f);

            ImGui::End();

            f32 speed = 0.05f;

            Input* input = (Input*)_gameMemory.Input;
            cameraPosition += (f32)input->Keys[KEYCODE_D].Down * glm::vec3(-speed, 0, 0);
            cameraPosition += (f32)input->Keys[KEYCODE_A].Down * glm::vec3(speed, 0, 0);
            cameraPosition += (f32)input->Keys[KEYCODE_W].Down * glm::vec3(0, 0, speed);
            cameraPosition += (f32)input->Keys[KEYCODE_S].Down * glm::vec3(0, 0, -speed);
            cameraPosition += (f32)input->Keys[KEYCODE_Q].Down * glm::vec3(0, -speed, 0);
            cameraPosition += (f32)input->Keys[KEYCODE_E].Down * glm::vec3(0, speed, 0);

            glm::mat4 translation = glm::translate(glm::mat4(1.0f), -cameraPosition);
            glm::mat4 rotation = glm::mat4_cast(glm::conjugate(cameraRotation));
            glm::mat4 camera = rotation * translation;

            Debug_Update(&_gameMemory);

            ImGui::Render();

            const u64 packetsCapacity = 1024;
            RenderPacket packets[packetsCapacity];
            u64 packetsCount = 0;
            
            Entities* entities = (Entities*)_gameMemory.Entities;
            FillRenderPackets(entities->FirstTopLevelEntity, packets, packetsCapacity, &packetsCount);

            // NOTE(yarik): Rendering Navigation stuff
            if (_gameMemory.NavMesh)
            {
                NavMesh* navMesh = (NavMesh*)_gameMemory.NavMesh;
                
                if (navMesh->DrawBigMesh)
                {
                    packets[packetsCount] = {};
                    packets[packetsCount].Mesh = &navMesh->BigMesh;
                    packets[packetsCount].Material = &Assets_Get(9, AssetType_Material)->Material;
                    packets[packetsCount].EntityId = 999;
                    packets[packetsCount].Transform = glm::identity<glm::mat4x4>();

                    packetsCount++;
                }

                if (navMesh->DrawPolyMeshDetail)
                {
                    packets[packetsCount] = {};
                    packets[packetsCount].Mesh = &navMesh->PolyMeshDetailMesh;
                    packets[packetsCount].Material = &Assets_Get(8, AssetType_Material)->Material;
                    packets[packetsCount].EntityId = 1000;
                    packets[packetsCount].Transform = glm::identity<glm::mat4x4>();
                
                    packetsCount++;
                }
            }

            for (i32 i = 0; i < straightCount-1; i++)
            {
                glm::vec3 start = *(glm::vec3*)&straightPath[i * 3];
                glm::vec3 end = *(glm::vec3*)&straightPath[(i + 1) * 3];

                Debug_Line(start, end, red);
            }
            
            RenderFrame(packets, packetsCount, camera);
            
            Memory::Arena_Free(_gameMemory.FrameArena, frameStart);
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