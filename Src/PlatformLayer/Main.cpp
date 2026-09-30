#include "Main.h"

#include <SDL3/SDL.h>

#include "LLM.h"
#include "Entity.h"
#include "Rendering.h"
#include "Physics.h"
#include "Assets.h"
#include "Input.h"
#include "Navigation.h"
#include "Serialization.h"
#include "Editor.h"
#include <DetourNavMeshQuery.h>

#ifndef BIN_NAME
#define BIN_NAME "PlatformLayer.exe"
#endif

static Page s_PageAllocator;
static GameCode s_GameCode;

// CONSIDER(yarik): This is very sketchy right now. Consider moving into GameMemory
bool g_IsGameRunning;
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
            Model* model = &Assets_Get(currentEntity->Graphics.Model, AssetType_Model)->Model;

            for (i32 i = 0; i < model->MeshCount; i++)
            {
                Mesh* mesh = &Assets_Get(model->Meshes[i], AssetType_Mesh)->Mesh;
                Material* material = &Assets_Get(currentEntity->Graphics.Materials[i], AssetType_Material)->Material;

                RenderPacket packet = RenderPacket{};

                packet.Mesh = mesh;
                packet.Material = material;
                packet.ID = currentEntity->Handle;
                packet.Transform = currentEntity->WorldTRS;

                if (packet.Material->IsOpaque) Renderer_EnqueueDraw(&packet, 1, RenderListIndex_Opaque);
                else Renderer_EnqueueDraw(&packet, 1, RenderListIndex_Transparent);
            }
        }
        else if (currentEntity->Type == EntityType_Light)
        {
            Transform worldPose = Entity_GetWorldPose(currentEntity->Handle);
            currentEntity->Data.Light.Position  = glm::vec4(worldPose.Position, 1);
            currentEntity->Data.Light.Direction = glm::vec4(worldPose.Rotation * glm::vec3(0, 0, -1), 0);
            Renderer_EnqueueLight(&currentEntity->Data.Light);
        }
    }
}

void Game_Start(GameMemory* gameMemory)
{
    World* world = (World*)gameMemory->World;
    Input* input = (Input*)gameMemory->Input;
    Editor* editor = (Editor*)gameMemory->Editor;

    EntityIterator entityIterator = Entity_Iterator(EntityIteratorType_Linear);
    while (Entity_IteratorNext(&entityIterator))
    {
        Entity* entity = Entity_Get(entityIterator.Current);

        switch (entity->Type)
        {
            case EntityType_Player:
            case EntityType_Scientist:
            {
                entity->MoveSpeed = ENTITY_MOVE_SPEED_NORMAL;
            }
            break;

            case EntityType_Door:
            {
                entity->Data.Door.OpenPositionOffset = glm::vec3(-2,0,0);
            }
            break;

            case EntityType_Interact:
            {
                if (entity->Data.Interact.Type == InteractType_Door)
                {
                    Entity* door = Entity_Get(entity->Data.Interact.ParamsStatic[0].Entity);
                    Assert(door->Type == EntityType_Door && "Sanity Check");

                    door->Data.Door.InteractHandle = entity->Handle;
                }
            }
            break;

            default:
                break;
        }
    }
}

void Game_Update(GameMemory* gameMemory)
{
    World* world = (World*)gameMemory->World;
    Input* input = (Input*)gameMemory->Input;
    Editor* editor = (Editor*)gameMemory->Editor;

    // TODO(yarik): This is stupid, but it works for now. Read NOTE below for more info.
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
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * player->MoveSpeed;
                    Physics_SetVelocity(player->Rigidbody.Ptr, velocity);

                    f32 distanceToNearest = FLT_MAX;
                    Entity* nearestEntity = Entity_Get(ENTITY_NIL_HANDLE);

                    EntityIterator targetIterator = Entity_Iterator(EntityIteratorType_Linear);
                    while (Entity_IteratorNext(&targetIterator))
                    {
                        Entity* target = Entity_Get(targetIterator.Current);

                        glm::vec3 playerPos = Entity_BuildWorldTRS(player->Handle)[3];
                        glm::vec3 targetPos = Entity_BuildWorldTRS(target->Handle)[3];
                        f32 distance = glm::length(targetPos - playerPos);

                        if (distance < distanceToNearest
                            && (target->Type == EntityType_Interact || target->Type == EntityType_Prop)
                            && target->Handle != player->HeldProp)
                        {
                            distanceToNearest = distance;
                            nearestEntity = target;
                        }

#if 0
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
#endif
                    }

                    if (input->Keys[KEYCODE_G].Pressed)
                    {
                        if (player->HeldProp != ENTITY_NIL_HANDLE)
                        {
                            Entity_DropProp(player->Handle);
                        }
                    }

                    if (distanceToNearest <= 1.5f)
                    {
                        Renderer_EnqueueOutline(nearestEntity->Handle);

                        if (input->Keys[KEYCODE_F].Pressed)
                        {
                            switch (nearestEntity->Type)
                            {
                                case EntityType_Interact:
                                {
                                    switch (nearestEntity->Data.Interact.Type)
                                    {
                                        case InteractType_Door:
                                        {
                                            Entity* door = Entity_Get(nearestEntity->Data.Interact.ParamsStatic[0].Entity);
                                            if (door->Handle != ENTITY_NIL_HANDLE)
                                            {
                                                Assert(door->Type == EntityType_Door && "Sanity Check");
                                                Entity_InteractWithDoor(door->Handle);
                                            }
                                        }
                                        break;

                                        case InteractType_LightSwitch:
                                        {
                                            bool enableLights = false;
                                            for (i32 i = 0; i < INTERACT_PARAM_COUNT; i++)
                                            {
                                                Entity* light = Entity_Get(nearestEntity->Data.Interact.ParamsStatic[i].Entity);
                                                if (light->Handle != ENTITY_NIL_HANDLE)
                                                {
                                                    enableLights = !light->Enabled;
                                                    break;
                                                }
                                            }

                                            nearestEntity->Data.Interact.ParamsDynamic[0].Bool = enableLights;
                                            Entity_InteractWithLightSwitch(nearestEntity->Handle);
                                        }
                                        break;
                                    }
                                }
                                break;

                                case EntityType_Prop:
                                {
                                    if (player->HeldProp == ENTITY_NIL_HANDLE)
                                    {
                                        Entity_TakeProp(player->Handle, nearestEntity->Handle);
                                    }
                                }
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

        if (currentEntity->Components & EntityComponent_AI)
        {
            LLMPlanner_UpdateObservations(currentEntity->Handle);

            LLMConversation* currentConversation = (LLMConversation*)currentEntity->AI.CurrentConversation;
            if (currentConversation != nullptr)
            {
                f32 pi32 = 3.1415926535897f;
                f32 phaseShifts[3] = { 0, pi32 / 3, 2 * pi32 / 3 };

                Entity* thinkingAnimation = Entity_Get(currentEntity->FirstChild);
                Entity* thinkingDot = Entity_Get(thinkingAnimation->FirstChild);
                for (i32 i = 0; i < 3; i++)
                {
                    f32 seconds = SDL_GetTicks() / 1000.0f;
                    f32 t = (3 * seconds) - phaseShifts[i];
                    f32 sinT = sin(t);
                    f32 y = sinT < 0 ? 0 : sinT / 5;

                    f32 defaultY = 0.175f;
                    thinkingDot->Transform.Position.y = defaultY + y;

                    thinkingDot = Entity_Get(thinkingDot->NextSibling);
                }

                Entity_UpdateWorldTRSRecursive(thinkingAnimation->Handle);
            }
        }
    }
}

int main(int argc, char* argv[])
{
    Page_InitInPlace(&s_PageAllocator, GiB(8), GiB(4));
    Allocator backingAllocator = Wrap(AllocatorType_Page, &s_PageAllocator);

    g_GameMemory = {};
    g_GameMemory.PermanentArena = Arena_InitAllocator(backingAllocator, GiB(2), AllocatorFlags_AllowChaining);
    g_GameMemory.FrameArena = Arena_InitAllocator(backingAllocator, GiB(1), AllocatorFlags_None);
    g_GameMemory.SerializationArena = Arena_InitAllocator(backingAllocator, MiB(64), AllocatorFlags_None);

    // Set up Random State
    {
        SDL_Time time = 0;
        SDL_GetCurrentTime(&time);
        g_GameMemory.RandomState = 0x123456789abcdefULL ^ time;
    }

    g_IsGameRunning = true;

    SDL_SetLogPriority(SDL_LOG_CATEGORY_RENDER, SDL_LOG_PRIORITY_VERBOSE);
    SDL_SetAppMetadata("Krisa", "v0.0.1", "com.circus.krisa");
    Assert(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_VIDEO) && "SDL failed to initialize!");

    // Loading the config
    {
        Config defaultConfig{};
        {
            defaultConfig.WindowSize = glm::vec2(1600, 900);
            defaultConfig.DataPath = STR("Data");
            defaultConfig.LLMPath = String{};
        }

        bool loaded = false;

        String configPath = GetConfigFilePath();
        if (!Path_Exists(configPath))
        {
            goto SaveDefaultConfig;
        }

        String serialized = File_Read(configPath, g_GameMemory.FrameArena);
        if (serialized.Size < 1 || serialized.Data == nullptr)
        {
            goto SaveDefaultConfig;
        }

        if (!DeserializeConfig(serialized, &g_GameMemory.Config, g_GameMemory.PermanentArena))
        {
            goto SaveDefaultConfig;
        }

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

            String dataPath = g_GameMemory.Config.DataPath;
            bool dataPathValid =
                dataPath.Size > 0
                && Path_Exists(dataPath)
                && Path_Target(dataPath) == PathTarget_Directory;
            if (!dataPathValid)
            {
                g_GameMemory.Config.DataPath = defaultConfig.DataPath;
                Path_CreateDirectory(g_GameMemory.Config.DataPath);
            }
        }

    SaveDefaultConfig:
        if (!loaded)
        {
            String dataDir = defaultConfig.DataPath;
            Path_CreateDirectory(dataDir);

            String serialized = SerializeConfig(&defaultConfig, g_GameMemory.FrameArena);
            File_Write(configPath, serialized);

            g_GameMemory.Config = defaultConfig;
        }
    }

    g_GameMemory.TimeScale = 1.0f;

    g_GameMemory.PlatformApi = {};
    g_GameMemory.PlatformApi.PlaceholderFunction = SayHelloFromPlatformLayer;

    // Load Game Code
    {
        String sourceDllPath = STR("./Game.dll");
        String tempDllPath = STR("./Game_Temp.dll");

        Marker marker = Arena_Marker(g_GameMemory.FrameArena);
        const char* sourceDllPathCStr = Str_ToCStr(sourceDllPath);
        const char* tempDllPathCStr = Str_ToCStr(tempDllPath);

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
    Coroutine_Init();
    Navigation_Init(&g_GameMemory);
    BehaviourTrees_Init(&g_GameMemory);
    LLMPlanner_Init(&g_GameMemory);
    Editor_Init(&g_GameMemory);
    LLM_Init();

    World* world = (World*)g_GameMemory.World;

    // Initial World Loading
    {
        u64 count = 0;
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
            world->Info.Name = STR("Default");
        }
    }

    // Main Loop
    while (g_IsGameRunning)
    {
        u64 frameStartNS = SDL_GetTicksNS();

        Marker frameStart = Arena_Marker(g_GameMemory.FrameArena);

        // Game Code Hot-Reload
        {
            Marker marker = Arena_Marker(g_GameMemory.FrameArena);

            const char* sourceDllPathCStr = Str_ToCStr(s_GameCode.SourceDllPath);
            const char* tempDllPathCStr = Str_ToCStr(s_GameCode.TempDllPath);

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

        Editor* editor = (Editor*)g_GameMemory.Editor;
        Camera* camera = (Camera*)g_GameMemory.Camera;

        // Update Input
        {
            Input_BeginFrame(camera->Viewport.Min);

            u32 keyboardCaptureCount = 0;

            SDL_Event event;
            while (SDL_PollEvent(&event))
            {
                switch (event.type)
                {
                    case SDL_EVENT_QUIT:
                    {
                        SDL_Log("Quit requested");
                        g_IsGameRunning = false;
                    } break;
                }
                ImGui_ImplSDL3_ProcessEvent(&event);

                bool imGuiCapturedMouse = io.WantCaptureMouse && !editor->PassthroughMouseInput;
                bool imGuiCapturedKeyboard = io.WantCaptureKeyboard && !editor->PassthroughKeyboardInput;
                Input_ProcessEvent(&event, imGuiCapturedMouse, imGuiCapturedKeyboard);

                keyboardCaptureCount += imGuiCapturedKeyboard;
            }

            // TODO(yarik): Figure out better solution
            // NOTE(yarik): Clear keyboard input, if ImGui captured it
            if (keyboardCaptureCount > 0)
            {
                Input* input = (Input*)g_GameMemory.Input;
                memset(input->Keys, 0, sizeof(Key) * KEYCODE_COUNT);
            }
        }

        ImGui_ImplVulkan_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        // Update Systems and Game
        if (world->WorldMode == WorldMode_Play)
        {
            if (!world->Started)
            {
                Game_Start(&g_GameMemory);
                world->Started = true;
            }

            // NOTE(yarik): Update AI
            {
                LLMPlanner* planner = (LLMPlanner*)g_GameMemory.LLMPlanner;
                EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
                while (Entity_IteratorNext(&iterator))
                {
                    Entity* entity = Entity_Get(iterator.Current);
                    if (!entity->AI.IsActive)
                    {
                        continue;
                    }
#if 0
                    Assert(entity->AI.BehaviourTree.TemplateId != 0 && "Invalid Behaviour Tree");

                    AITreeResult result = BT_Tree_Evaluate(entity->Handle, &entity->AI.BehaviourTree);
                    if (result == AITreeResult_ResetTree)
                    {
                        BT_Tree_Reset(&entity->AI.BehaviourTree, entity->AI.NodeOverrides, entity->AI.NodeOverridesCount);
                    }
#else
                    if (entity->AI.Goal.Size < 1)
                    {
                        //STR("Bring all boxes from Lab1 to Hallway.")
                        entity->AI.Goal = STR("Explore all rooms. After all room have been explored, bring all found cardboard boxes into Hallway and drop them there. You can only pick up ONE box at a time. Your goal is to have all cardboard boxes in the Hallway.");
                    }

                    String failureReason = String{};
                    AI_TickPlanResult result = AI_TickPlan(entity->Handle, &failureReason);
                    if (result != AI_TickPlanResult_Continue)
                    {
                        switch (result)
                        {
                            case AI_TickPlanResult_NoStrategy:
                            {
                                if (entity->AI.CurrentConversation == nullptr)
                                {
                                    entity->AI.CurrentConversation = LLMPlanner_StartDevisingStrategyFor(entity->Handle);
                                }
                                else
                                {
                                    LLMConversation* currentConversation = (LLMConversation*)entity->AI.CurrentConversation;
                                    SDL_LockSpinlock(&currentConversation->Lock);
                                    LLMStage* lastStage = currentConversation->LastStage;
                                    if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
                                    {
                                        entity->AI.Strategy = lastStage->CleanResponse;
                                        entity->AI.CurrentConversation = nullptr;
                                    }
                                    SDL_UnlockSpinlock(&currentConversation->Lock);
                                }
                            }
                            break;

                            case AI_TickPlanResult_FinishedPlan:
                            {
                                Assert(entity->AI.Plan != nullptr && "Sanity Check");

                                Pool_Free(planner->PlanPool, entity->AI.Plan);
                                entity->AI.Plan = nullptr;
                            }
                            case AI_TickPlanResult_NoPlan:
                            {
                                Assert(entity->AI.Plan == nullptr && "Sanity Check");
                                if (entity->AI.CurrentConversation == nullptr) // start devising
                                {
                                    entity->AI.CurrentConversation = LLMPlanner_StartDevisingPlanFor(entity->Handle);

                                    Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
                                    thinkingAnimation->Enabled = true;
                                }
                                else // tick untill done
                                {
                                    LLMConversation* currentConversation = (LLMConversation*)entity->AI.CurrentConversation;
                                    SDL_LockSpinlock(&currentConversation->Lock);
                                    LLMStage* lastStage = currentConversation->LastStage;
                                    if (HAS_FLAGS(lastStage->State, LLMStageState_CompletedBit))
                                    {
                                        LLMPlanner_ParsingResult result = LLMPlanner_ParseResponse(lastStage->Response);
                                        entity->AI.Plan = result.Plan;
                                        //entity->AI.Progress = Str_Copy(result.Progress, g_GameMemory.PermanentArena);
                                        entity->AI.CurrentConversation = nullptr;

                                        Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
                                        thinkingAnimation->Enabled = false;
                                    }
                                    SDL_UnlockSpinlock(&currentConversation->Lock);
                                }
                            }
                            break;

                            case AI_TickPlanResult_FailedAction:
                            {
                                Assert(entity->AI.Plan != nullptr && "Sanity Check");

                                AIAction failedAction = entity->AI.Plan->Actions[entity->AI.Plan->CurrentAction.Index];
                                entity->AI.CurrentConversation = LLMPlanner_StartDevisingPlanFor(entity->Handle, &failedAction, failureReason);

                                Pool_Free(planner->PlanPool, entity->AI.Plan);
                                entity->AI.Plan = nullptr;

                                Entity* thinkingAnimation = Entity_Get(entity->FirstChild);
                                thinkingAnimation->Enabled = true;
                            }
                            break;

                            default:
                                break;
                        }
                    }
#endif
                }
            }

            Physics_Update(g_GameMemory.DeltaTimeS);

            Coroutine_UpdateAll();

            s_GameCode.GameUpdate(&g_GameMemory);
        }

        // Reset viewport to fullscreen
        {
            Camera* camera = (Camera*)g_GameMemory.Camera;
            camera->RenderToSwapchain = true;

            camera->Viewport.Min = glm::vec2(0, 0);
            i32 width, height;
            SDL_GetWindowSize(window, &width, &height);
            camera->Viewport.Max = glm::vec2(width, height);
        }

        // Update Editor
        Editor_Update(&g_GameMemory);

        // Draw World Hierarchy
        EnqueueEntityDraw(world->Root);

        // Draw Navigation stuff
        {
            if (world->NavMesh)
            {
                Assets* assets = (Assets*)g_GameMemory.Assets;

                if (world->DrawPolyMeshDetail)
                {
                    RenderPacket packet = RenderPacket{};
                    packet.Mesh = &world->PolyMeshDetailMesh;
                    packet.Material = &Assets_Get(assets->Engine.Materials.BlueTransparent, AssetType_Material)->Material;
                    packet.ID = ENTITY_NIL_HANDLE;
                    packet.Transform = glm::identity<glm::mat4x4>();

                    Renderer_EnqueueDraw(&packet, 1, RenderListIndex_Transparent);
                }
            }
        }

        // Render Frame
        Renderer_RenderFrame(camera);

        // Calculate Delta Time
        {
            u64 frameEndNS = SDL_GetTicksNS();
            u64 deltaTimeNS = frameEndNS - frameStartNS;
            f32 deltaTime = SDL_NS_TO_SECONDS((f32)deltaTimeNS);
            g_GameMemory.UnscaledDeltaTimeS = deltaTime >= 1.0f ? 0.01666f : deltaTime;
            g_GameMemory.DeltaTimeS = g_GameMemory.UnscaledDeltaTimeS * g_GameMemory.TimeScale;
        }

        World_HandleDeferredCommand();

        // Collect Performance Info
        if (editor->PerformanceMonitor.CollectData)
        {
            // Frame Time
            {
                u32 sampleIndex = (editor->PerformanceMonitor.DeltaTime.LastSampleIndex++) % editor->PerformanceMonitor.DeltaTime.SampleCount;
                f32 sample = g_GameMemory.UnscaledDeltaTimeS * 1000.0f;
                editor->PerformanceMonitor.DeltaTime.Samples[sampleIndex] = sample;
            }

            // Frame Arena
            {
                u32 sampleIndex = (editor->PerformanceMonitor.FrameArena.LastSampleIndex++) % editor->PerformanceMonitor.FrameArena.SampleCount;
                f32 sample = (f32)g_GameMemory.FrameArena->Allocated;
                editor->PerformanceMonitor.FrameArena.Samples[sampleIndex] = sample;
            }
        }

        // Freeing the Frame Arena
        Arena_Free(g_GameMemory.FrameArena, frameStart);

        if (g_GameMemory.RebootRequested)
        {
            String binPath = Path_Format(g_GameMemory.FrameArena, PathStyle_SystemAbsolute, "%s/" BIN_NAME, SDL_GetBasePath());

            const char* args[2]{};
            args[0] = (const char*)Str_ToCStr(binPath, g_GameMemory.PermanentArena);
            args[1] = nullptr;

            SDL_CreateProcess(args, false);
            break;
        }
    }

    LLM_Dispose();

    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    Win32UnloadGameCode(&s_GameCode);

    SDL_DestroyWindow(window);

    SDL_Quit();

    Page_DisposeAllocator(&s_PageAllocator);

    return 0;
}