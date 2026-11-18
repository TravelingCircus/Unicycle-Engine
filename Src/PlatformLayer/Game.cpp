#include "Game.h"
#include "Input.h"
#include "Entity.h"
#include "Assets.h"
#include "Rendering.h"
#include "Physics.h"
#include "Editor.h"
#include "AI.h"
#include "LLM.h"
#include "Easings.h"
#include <SDL3/SDL.h>

// TODO(yarik): We really shouldn't be using it here. Try to avoid it 
extern GameMemory g_GameMemory;

GAME_START(Game_Start)
{
    World* world = (World*)gameMemory->World;
    Input* input = (Input*)gameMemory->Input;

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
            entity->InteractionRange = ENTITY_INTERACTION_RANGE_NORMAL;

            if (entity->Components & EntityComponentFlags_AI)
            {
                //entity->AI.UseLLMPlanning = true;

                entity->AI.PlanningQuestion = STR("What action should you perform next, in order to achieve stated goal?");
                entity->AI.AssessmentQuestion = STR("Have you already achieved your current goal?");

                WorldModel_UpdateObservations(entity->Handle);
            }
        }
        break;

        case EntityType_Door:
        {
            Entity* door = entity;

            door->Data.Door.OpenPositionOffset = glm::vec3(-2, 0, 0);
            
            Entity* lock = Entity_Get(door->Data.Door.LockHandle);
            door->Data.Door.LockOriginalPosition = lock->Transform.Position;
            door->Data.Door.LockOriginalRotation = lock->Transform.Rotation;
            
            Entity* lockArm = Entity_Get(lock->FirstChild);
            door->Data.Door.LockArmOriginalPosition = lockArm->Transform.Position;
            door->Data.Door.LockArmOriginalRotation = lockArm->Transform.Rotation;

            // Play Lock Animation
            if (lock->Handle != ENTITY_NIL_HANDLE)
            {
                if (door->Data.Door.IsLocked)
                {
                    lockArm->Transform.Position = door->Data.Door.LockArmOriginalPosition;
                    lockArm->Transform.Rotation = door->Data.Door.LockArmOriginalRotation;

                }
                else
                {
                    glm::vec3 axis = glm::vec3(0.0f, 1.0f, 0.0f);
                    lockArm->Transform.Position = door->Data.Door.LockArmOriginalPosition + glm::vec3(0.0f, 0.2f, 0.0f);
                    lockArm->Transform.Rotation = glm::rotate(door->Data.Door.LockArmOriginalRotation, PI32, axis);
                }
            }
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

        case EntityType_Prop:
        {
            if (entity->Data.Prop.Type == PropType_CardboardBox)
            {
                if (entity->Data.Prop.CardboardBox.ContainedProp == ENTITY_NIL_HANDLE)
                {
                    entity->Graphics.Model = Assets_GetById(AssetId_FromString(STR("Data/Assets/CardboardBoxOpen.glb|Model0")), AssetType_Model)->Handle;
                }
                else
                {
                    Physics_Pause(Entity_Get(entity->Data.Prop.CardboardBox.ContainedProp)->Rigidbody.Ptr);
                }
            }
        }
        break;

        default:
            break;
        }
    }
}

static void Game_HandlePlayerInteractions(GameMemory* gameMemory, Entity* controlledEntity)
{
    Input* input = (Input*)gameMemory->Input;
    Editor* editor = (Editor*)gameMemory->Editor;

    f32 distanceToNearest = FLT_MAX;
    Entity* nearestEntity = Entity_Get(ENTITY_NIL_HANDLE);

    EntityIterator targetIterator = Entity_Iterator(EntityIteratorType_Linear);
    while (Entity_IteratorNext(&targetIterator))
    {
        Entity* target = Entity_Get(targetIterator.Current);

        glm::vec3 playerPos = Entity_BuildWorldTRS(controlledEntity->Handle)[3];
        glm::vec3 targetPos = Entity_BuildWorldTRS(target->Handle)[3];
        f32 distance = glm::length(targetPos - playerPos);

        if (distance < distanceToNearest
            && (target->Type == EntityType_Scientist || target->Type == EntityType_Interact || target->Type == EntityType_Prop)
            && target->Handle != controlledEntity->HeldProp
            && target->Enabled)
        {
            distanceToNearest = distance;
            nearestEntity = target;
        }
    }

    if (input->Keys[KEYCODE_G].Pressed) // Drop Held Prop
    {
        if (controlledEntity->HeldProp != ENTITY_NIL_HANDLE)
        {
            Game_DropProp(controlledEntity->Handle);
        }
    }

    if (input->Keys[KEYCODE_E].Pressed) // Use Held Prop
    {
        if (controlledEntity->HeldProp != ENTITY_NIL_HANDLE)
        {
            Entity* heldProp = Entity_Get(controlledEntity->HeldProp);

            switch (heldProp->Data.Prop.Type)
            {
            case PropType_CardboardBox:
            {
                Game_Unbox(heldProp->Handle);
            }
            break;

            default:
                break;
            }
        }
    }

    if (distanceToNearest <= controlledEntity->InteractionRange)
    {
        Renderer_EnqueueOutline(nearestEntity->Handle);

        if (input->Keys[KEYCODE_F].Pressed)
        {
            switch (nearestEntity->Type)
            {
                case EntityType_Scientist:
                {
                    editor->AgentInteraction.Agent = nearestEntity->Handle;
                    editor->Windows[EditorWindowType_AgentInteraction].Open = true;

                    editor->DrawUI = true;
                    MemoryZero(input->Keys, sizeof(Key) * KEYCODE_COUNT);
                }
                break;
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

                            Entity* key = Entity_Get(controlledEntity->HeldProp);
                            bool hasKey =
                                key->Handle != ENTITY_NIL_HANDLE
                                && key->Type == EntityType_Prop
                                && key->Data.Prop.Type == PropType_Key;

                            if (hasKey)
                            {
                                if (key->Data.Prop.Key.TargetDoor == ENTITY_NIL_HANDLE
                                    || key->Data.Prop.Key.TargetDoor == door->Handle)
                                {
                                    if (door->Data.Door.IsOpen)
                                    {
                                        Game_InteractWithDoor(door->Handle);
                                    }
                                    else if (door->Data.Door.IsLocked)
                                    {
                                        Game_UnlockDoor(door->Handle);
                                    }
                                    else
                                    {
                                        Game_LockDoor(door->Handle);
                                    }
                                }
                            }
                            else if (door->Data.Door.IsLocked)
                            {
                                Game_WobbleLockError(door->Handle);
                            }
                            else
                            {
                                Game_InteractWithDoor(door->Handle);
                            }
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
                        Game_InteractWithLightSwitch(nearestEntity->Handle);
                    }
                    break;
                    }
                }
                break;

                case EntityType_Prop:
                {
                    if (controlledEntity->HeldProp == ENTITY_NIL_HANDLE)
                    {
                        Game_TakeProp(controlledEntity->Handle, nearestEntity->Handle);
                        break;
                    }

                    Entity* heldProp = Entity_Get(controlledEntity->HeldProp);
                    if (heldProp->Data.Prop.Type == PropType_CardboardBox
                        && heldProp->Data.Prop.CardboardBox.ContainedProp == ENTITY_NIL_HANDLE)
                    {
                        Game_BoxProp(nearestEntity->Handle, heldProp->Handle);
                        break;
                    }

                }
                break;
            }
        }
    }
}

GAME_UPDATE(Game_Update)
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

                    Game_HandlePlayerInteractions(gameMemory, player);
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
                        Physics_ChangeRigidBodyType(scientist->Rigidbody.Ptr, &scientist->Rigidbody.BodyType, RigidbodyType_Dynamic);
                        Physics_SetVelocity(scientist->Rigidbody.Ptr, glm::vec3(5.0f, 7.5f, -3.5f));

                        player->Enabled = true;
                        if (HAS_FLAGS(player->Components, EntityComponentFlags_Rigidbody))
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
                        glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * scientist->MoveSpeed;
                        Physics_SetVelocity(scientist->Rigidbody.Ptr, velocity);
                    }
                }
                else if (scientist->Handle == editor->SelectedEntity
                    && !scientist->AI.IsActive
                    && world->ControlAI)
                {
                    glm::vec3 velocity = glm::vec3(input->MoveAxis.x, 0, input->MoveAxis.y) * scientist->MoveSpeed;
                    Physics_SetVelocity(scientist->Rigidbody.Ptr, velocity);

                    Game_HandlePlayerInteractions(gameMemory, scientist);
                }
            }
            break;

            case EntityType_Door:
            {
                Entity* door = currentEntity;

                // Levitate lock
                Entity* lock = Entity_Get(door->Data.Door.LockHandle);
                if (lock->Handle != ENTITY_NIL_HANDLE)
                {
                    f32 seconds = SDL_GetTicks() / 1000.0f;
                    f32 y = glm::sin(seconds * 1.1f) * 0.05f;

                    lock->Transform.Position.y = door->Data.Door.LockOriginalPosition.y + y;

                    f32 t = glm::sin(seconds * 0.9f) * PI32 / 60.0f;
                    lock->Transform.Rotation = glm::rotate(door->Data.Door.LockOriginalRotation, t, glm::vec3(0.0f, 0.0f, 1.0f));

                    Entity_UpdateWorldTRSRecursive(lock->Handle);
                }
            }
            break;

            default:
                break;
        }

        if (currentEntity->Components & EntityComponentFlags_AI)
        {
            WorldModel_UpdateObservations(currentEntity->Handle);

            LLMConversation* planningConversation = (LLMConversation*)currentEntity->AI.PlanningConversation;
            if (planningConversation != nullptr)
            {
                Entity* thinkingAnimation = Entity_Get(currentEntity->FirstChild);
                if (thinkingAnimation->Enabled)
                {
                    f32 phaseShifts[3] = { 0, PI32 / 3, 2 * PI32 / 3 };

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
}

#pragma region Interactions

struct ChangeLockStateCoroutine
{
    EntityHandle Door;
    EntityHandle Lock;
    EntityHandle LockArm;
    bool LockDoor;
    f32 StateChangeStartTime;
    glm::vec3 StartingLockArmPosition;
    glm::vec3 TargetLockArmPosition;
    glm::quat StartingLockArmRotation;
    glm::quat TargetLockArmRotation;
};

static COROUTINE(Game_ChangeLockState_Animation)
{
    ChangeLockStateCoroutine* data = (ChangeLockStateCoroutine*)dataPtr;

    Entity* lockArm = Entity_Get(data->LockArm);
    if (lockArm->Handle == ENTITY_NIL_HANDLE)
    {
        // Failed
        return true;
    }

    const f32 duration = 1.0f;
    f32 seconds = SDL_GetTicks() / 1000.0f;
    f32 x = (seconds - data->StateChangeStartTime) / duration;
    
    bool firstStage = x <= 0.5f;
    f32 t = firstStage
        ? Easings_InOutQuart(x * 2)
        : Easings_InOutQuart(Max(0.0f, x - 0.5f) * 2);
    t = Clamp(0.0f, t, 1.0f);

    if (data->LockDoor)
    {
        if (firstStage)
        {
            lockArm->Transform.Rotation = glm::slerp(data->StartingLockArmRotation, data->TargetLockArmRotation, t);
        }
        else
        {
            lockArm->Transform.Position = glm::mix(data->StartingLockArmPosition, data->TargetLockArmPosition, t);
        }
    }
    else
    {
        if (firstStage)
        {
            lockArm->Transform.Position = glm::mix(data->StartingLockArmPosition, data->TargetLockArmPosition, t);
        }
        else
        {
            lockArm->Transform.Rotation = glm::slerp(data->StartingLockArmRotation, data->TargetLockArmRotation, t);
        }
    }

    Entity_UpdateWorldTRSRecursive(lockArm->Handle);
    
    if (x >= 1.0f)
    {
        Entity* targetDoor = Entity_Get(data->Door);
        if (targetDoor->Handle == ENTITY_NIL_HANDLE)
        {
            // Failed
            return true;
        }

        targetDoor->Data.Door.IsLocked = data->LockDoor;
        targetDoor->Data.Door.IsChangingState = false;
        return true;
    }

    return false;
}

void Game_LockDoor(EntityHandle doorHandle)
{
    Entity* door = Entity_Get(doorHandle);
    Assert(door->Handle != ENTITY_NIL_HANDLE);
    Assert(door->Type == EntityType_Door);
    Assert(door->Data.Door.LockHandle != ENTITY_NIL_HANDLE);

    if (door->Data.Door.IsChangingState)
    {
        return;
    }

    ChangeLockStateCoroutine data{};
    {
        Entity* lock = Entity_Get(door->Data.Door.LockHandle);
        Entity* lockArm = Entity_Get(lock->FirstChild);

        data.Door = door->Handle;
        data.Lock = lock->Handle;
        data.LockArm = lockArm->Handle;
        
        data.LockDoor = true;
        
        f32 seconds = SDL_GetTicks() / 1000.0f;
        data.StateChangeStartTime = seconds;
        
        glm::vec3 axis = glm::vec3(0.0f, 1.0f, 0.0f);
        data.StartingLockArmPosition = door->Data.Door.LockArmOriginalPosition + glm::vec3(0.0f, 0.2f, 0.0f);
        data.StartingLockArmRotation = glm::rotate(door->Data.Door.LockArmOriginalRotation, PI32, axis);

        data.TargetLockArmPosition = door->Data.Door.LockArmOriginalPosition;
        data.TargetLockArmRotation = door->Data.Door.LockArmOriginalRotation;
        
        lockArm->Transform.Position = data.StartingLockArmPosition;
        lockArm->Transform.Rotation = data.StartingLockArmRotation;
    }

    door->Data.Door.IsChangingState = true;

    Coroutine_Start(
        STR("Lock Door"),
        door->Handle,
        ChangeLockStateCoroutine, &data,
        Game_ChangeLockState_Animation
    );
}

void Game_UnlockDoor(EntityHandle doorHandle)
{
    Entity* door = Entity_Get(doorHandle);
    Assert(door->Handle != ENTITY_NIL_HANDLE);
    Assert(door->Type == EntityType_Door);
    Assert(door->Data.Door.LockHandle != ENTITY_NIL_HANDLE);
    
    if (door->Data.Door.IsChangingState)
    {
        return;
    }

    ChangeLockStateCoroutine data{};
    {
        Entity* lock = Entity_Get(door->Data.Door.LockHandle);
        Entity* lockArm = Entity_Get(lock->FirstChild);

        data.Door = door->Handle;
        data.Lock = lock->Handle;
        data.LockArm = lockArm->Handle;

        data.LockDoor = false;

        f32 seconds = SDL_GetTicks() / 1000.0f;
        data.StateChangeStartTime = seconds;

        data.StartingLockArmPosition = door->Data.Door.LockArmOriginalPosition;
        data.StartingLockArmRotation = door->Data.Door.LockArmOriginalRotation;

        glm::vec3 axis = glm::vec3(0.0f, 1.0f, 0.0f);
        data.TargetLockArmPosition = lockArm->Transform.Position + glm::vec3(0.0f, 0.2f, 0.0f);
        data.TargetLockArmRotation = glm::rotate(lockArm->Transform.Rotation, PI32, axis);

        lockArm->Transform.Position = data.StartingLockArmPosition;
        lockArm->Transform.Rotation = data.StartingLockArmRotation;
    }

    door->Data.Door.IsChangingState = true;

    Coroutine_Start(
        STR("Unlock Door"),
        door->Handle,
        ChangeLockStateCoroutine, &data,
        Game_ChangeLockState_Animation
    );
}

struct WobbleLockErrorCoroutine
{
    EntityHandle Door;
    EntityHandle Lock;
    f32 StateChangeStartTime;
    glm::vec3 StartingLockPosition;
};

static COROUTINE(Game_WobbleLockError_Animation)
{
    WobbleLockErrorCoroutine* data = (WobbleLockErrorCoroutine*)dataPtr;

    Entity* lock = Entity_Get(data->Lock);
    if (lock->Handle == ENTITY_NIL_HANDLE)
    {
        // Failed
        return true;
    }

    const f32 duration = 0.2f;
    f32 seconds = SDL_GetTicks() / 1000.0f;
    f32 x = (seconds - data->StateChangeStartTime) / duration;

    f32 tx = glm::sin(x * 3 * PI32) * 0.1f;
    lock->Transform.Position.x = data->StartingLockPosition.x + tx;

    f32 tz = glm::sin(x * 4 * PI32) * 0.1f;
    lock->Transform.Position.z = data->StartingLockPosition.z + tz;

    Entity_UpdateWorldTRSRecursive(lock->Handle);

    f32 tm = glm::cos(x * 2 * PI32) * 0.25 + 0.75f;
    Material* material = &Assets_Get(lock->Graphics.Materials[0], AssetType_Material)->Material;
    material->Colour.g = tm;
    material->Colour.b = tm;

    if (x >= 1.0f)
    {
        Entity* targetDoor = Entity_Get(data->Door);
        if (targetDoor->Handle == ENTITY_NIL_HANDLE)
        {
            // Failed
            return true;
        }

        lock->Transform.Position.x = 0;
        lock->Transform.Position.z = 0;

        material->Colour.g = 1.0f;
        material->Colour.b = 1.0f;

        targetDoor->Data.Door.IsChangingState = false;
        return true;
    }

    return false;
}

void Game_WobbleLockError(EntityHandle doorHandle)
{
    Entity* door = Entity_Get(doorHandle);
    Assert(door->Handle != ENTITY_NIL_HANDLE);
    Assert(door->Type == EntityType_Door);
    Assert(door->Data.Door.LockHandle != ENTITY_NIL_HANDLE);

    if (door->Data.Door.IsChangingState)
    {
        return;
    }

    WobbleLockErrorCoroutine data{};
    {
        Entity* lock = Entity_Get(door->Data.Door.LockHandle);

        data.Door = door->Handle;
        data.Lock = lock->Handle;

        f32 seconds = SDL_GetTicks() / 1000.0f;
        data.StateChangeStartTime = seconds;

        data.StartingLockPosition = lock->Transform.Position;
    }

    door->Data.Door.IsChangingState = true;

    Coroutine_Start(
        STR("Wobble Lock Error"),
        door->Handle,
        WobbleLockErrorCoroutine, &data,
        Game_WobbleLockError_Animation
    );
}

struct AnimateDoorCoroutine
{
    EntityHandle Door;
    f32 StateChangeStartTime;
    glm::mat4x4 StartingWorldTRS;
    glm::quat StartingWorldRotation;
};

static COROUTINE(Game_InteractWithDoor_AnimateDoor)
{
    AnimateDoorCoroutine* data = (AnimateDoorCoroutine*)dataPtr;

    Entity* door = Entity_Get(data->Door);
    if (door->Handle == ENTITY_NIL_HANDLE)
    {
        // Failed
        return true;
    }

    f32 targetAngle = door->Data.Door.IsOpen
        ? PI32 / 2
        : -PI32 / 2;
    if (door->Data.Door.InvertDoorOpeningDirection)
    {
        targetAngle *= -1.0f;
    }

    const f32 duration = 0.75f;
    f32 seconds = SDL_GetTicks() / 1000.0f;
    f32 x = (seconds - data->StateChangeStartTime) / duration;
    
    f32 t = Easings_InOutQuart(x);

    glm::quat startRotation = data->StartingWorldRotation;
    glm::quat targetRotation = glm::rotate(startRotation, targetAngle, glm::vec3(0.0f, 1.0f, 0.0f));
    Physics_Teleport(door->Rigidbody.Ptr, data->StartingWorldTRS[3], glm::slerp(startRotation, targetRotation, t));

    if (x >= 1.0f)
    {
        Physics_Teleport(door->Rigidbody.Ptr, data->StartingWorldTRS[3], targetRotation);

        door->Data.Door.IsOpen = !door->Data.Door.IsOpen;
        door->Data.Door.IsChangingState = false;
        return true;
    }

    return false;
}

void Game_InteractWithDoor(EntityHandle doorHandle)
{
    Entity* door = Entity_Get(doorHandle);
    Assert(door->Handle != ENTITY_NIL_HANDLE);
    Assert(door->Type == EntityType_Door);

    if (door->Data.Door.IsChangingState)
    {
        return;
    }

    AnimateDoorCoroutine data{};
    {
        data.Door = door->Handle;
        f32 seconds = SDL_GetTicks() / 1000.0f;
        data.StateChangeStartTime = seconds;
        data.StartingWorldTRS = door->WorldTRS;
        data.StartingWorldRotation = Entity_GetWorldPose(door->Handle).Rotation;
    }

    door->Data.Door.IsChangingState = true;

    Coroutine_Start(
        STR("Animate Door"),
        door->Handle,
        AnimateDoorCoroutine, &data,
        Game_InteractWithDoor_AnimateDoor
    );
}

void Game_InteractWithLightSwitch(EntityHandle interactHandle)
{
    Entity* interact = Entity_Get(interactHandle);
    Assert(interact->Handle != ENTITY_NIL_HANDLE);
    Assert(interact->Type == EntityType_Interact);

    bool enableLights = interact->Data.Interact.ParamsDynamic[0].Bool;

    for (i32 i = 0; i < INTERACT_PARAM_COUNT; i++)
    {
        Entity* light = Entity_Get(interact->Data.Interact.ParamsStatic[i].Entity);
        if (light->Handle != ENTITY_NIL_HANDLE)
        {
            Assert(light->Type == EntityType_Light);
            light->Enabled = enableLights;
        }
    }
}

void Game_Unbox(EntityHandle boxHandle)
{
    Entity* box = Entity_Get(boxHandle);

    Assert(box->Type == EntityType_Prop);
    Assert(box->Data.Prop.Type == PropType_CardboardBox);

    Entity* containedProp = Entity_Get(box->Data.Prop.CardboardBox.ContainedProp);
    if (containedProp->Handle == ENTITY_NIL_HANDLE) return;

    containedProp->Enabled = true;
    Entity_Hierarchy_InsertAsLastChild(containedProp->Handle, ((World*)g_GameMemory.World)->Root, false);

    Physics_UnPause(containedProp->Rigidbody.Ptr);
    Physics_ChangeRigidBodyType(containedProp->Rigidbody.Ptr, &containedProp->Rigidbody.BodyType, RigidbodyType_Dynamic);
    Physics_Teleport(containedProp->Rigidbody.Ptr, box->WorldTRS[3], box->Transform.Rotation);
    Physics_SetVelocity(containedProp->Rigidbody.Ptr, glm::vec3(1, 3, 1));

    box->Data.Prop.CardboardBox.ContainedProp = ENTITY_NIL_HANDLE;
    box->Graphics.Model = Assets_GetById(AssetId_FromString(STR("Data/Assets/CardboardBoxOpen.glb|Model0")), AssetType_Model)->Handle;
}

struct AnimateBoxPropCoroutine
{
    EntityHandle Prop;
    EntityHandle Box;
    f32 StartTime;
    glm::vec3 PropStartPosition;
    glm::quat PropStartRotation;
};

static COROUTINE(Game_BoxProp_Animate)
{
    AnimateBoxPropCoroutine* data = (AnimateBoxPropCoroutine*)dataPtr;

    const f32 duration = 0.75f;
    f32 seconds = SDL_GetTicks() / 1000.0f;
    f32 t = (seconds - data->StartTime) / duration;

    Entity* prop = Entity_Get(data->Prop);
    Entity* box = Entity_Get(data->Box);

    glm::vec3 propPosition{};
    {
        f32 archHeight = 0.75f;

        glm::vec3 start = data->PropStartPosition; 
        glm::vec3 end = Entity_Get(data->Box)->WorldTRS[3];

        f32 archPos = 4.0f * archHeight * t * (1.0f - t);

        propPosition = glm::mix(start, end, t) + glm::vec3(0, archPos, 0);
    }

    glm::quat propRotation{};
    {
        propRotation = glm::slerp(data->PropStartRotation, box->Transform.Rotation, t);
    }

    if (t < 1.0f)
    {
        Physics_Teleport(prop->Rigidbody.Ptr, propPosition, propRotation);

        return false;
    }
    else
    {
        Physics_Pause(prop->Rigidbody.Ptr);
        
        Entity_Hierarchy_InsertAsFirstChild(prop->Handle, box->Handle, false);
        prop->Transform.Position = glm::vec3(0, 0, 0);
        prop->Transform.Rotation = glm::identity<glm::quat>();
        Entity_UpdateWorldTRSRecursive(prop->Handle);
        prop->Enabled = false;

        prop->Data.Prop.IsAnimating = false;
        box->Data.Prop.CardboardBox.ContainedProp = prop->Handle;

        box->Graphics.Model = Assets_GetById(AssetId_FromString(STR("Data/Assets/CardboardBox.glb|Model0")), AssetType_Model)->Handle;

        return true;
    }
}

void Game_BoxProp(EntityHandle propHandle, EntityHandle boxHandle)
{
    Entity* prop = Entity_Get(propHandle);
    Assert(prop->Handle != ENTITY_NIL_HANDLE);
    Assert(prop->Type == EntityType_Prop);

    Entity* box = Entity_Get(boxHandle);
    Assert(box->Handle != ENTITY_NIL_HANDLE);
    Assert(box->Type == EntityType_Prop);
    Assert(box->Data.Prop.Type == PropType_CardboardBox);

    if (prop->Data.Prop.IsAnimating
        || box->Data.Prop.CardboardBox.ContainedProp != ENTITY_NIL_HANDLE)
    {
        return;
    }

    AnimateBoxPropCoroutine coroutineData{};
    {
        Transform pose = Entity_GetWorldPose(propHandle);

        coroutineData.Prop = propHandle;
        coroutineData.Box = boxHandle;
        coroutineData.StartTime = SDL_GetTicks() / 1000.0f;
        coroutineData.PropStartPosition = pose.Position;
        coroutineData.PropStartRotation = pose.Rotation;
    };

    Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, &prop->Rigidbody.BodyType, RigidbodyType_Kinematic);
    Physics_SetVelocity(prop->Rigidbody.Ptr, glm::vec3(0));

    prop->Data.Prop.IsAnimating = true;

    Coroutine_Start(
        STR("Animate BoxProp"),
        box->Handle,
        AnimateBoxPropCoroutine, &coroutineData,
        Game_BoxProp_Animate
    );
}

struct AnimateTakePropCoroutine
{
    EntityHandle Prop;
    EntityHandle Holder;
    f32 StartTime;
    glm::vec3 StartPosition;
    glm::quat StartRotation;
};

static COROUTINE(Game_TakeProp_AnimateProp)
{
    AnimateTakePropCoroutine* data = (AnimateTakePropCoroutine*)dataPtr;

    Entity* prop = Entity_Get(data->Prop);
    Entity* holder = Entity_Get(data->Holder);

    if (prop->Handle == ENTITY_NIL_HANDLE
        || holder->Handle == ENTITY_NIL_HANDLE)
    {
        // Failed
        return true;
    }

    const f32 duration = 0.75f;
    f32 seconds = SDL_GetTicks() / 1000.0f;
    f32 t = (seconds - data->StartTime) / duration;

    glm::vec3 targetPosition = glm::vec3(holder->WorldTRS * glm::vec4(0, 1, -0.5f, 1));

    if (t < 1.0f)
    {
        Physics_Teleport(prop->Rigidbody.Ptr,
            glm::mix(data->StartPosition, targetPosition, t),
            glm::slerp(data->StartRotation, holder->Transform.Rotation, t)
        );

        return false;
    }
    else
    {
        Physics_Teleport(prop->Rigidbody.Ptr, targetPosition, holder->Transform.Rotation);
        Physics_Pause(prop->Rigidbody.Ptr);

        prop->Data.Prop.IsAnimating = false;

        holder->HeldProp = prop->Handle;
        holder->MoveSpeed = ENTITY_MOVE_SPEED_SLOW;

        return true;
    }
}

void Game_TakeProp(EntityHandle holderHandle, EntityHandle propHandle)
{
    Entity* holder = Entity_Get(holderHandle);
    Assert(holder->Handle != ENTITY_NIL_HANDLE);
    Assert(holder->HeldProp == ENTITY_NIL_HANDLE);

    Entity* prop = Entity_Get(propHandle);
    Assert(prop->Handle != ENTITY_NIL_HANDLE);
    Assert(prop->Type == EntityType_Prop);

    if (prop->Data.Prop.IsAnimating)
    {
        return;
    }

    AnimateTakePropCoroutine coroutineData{};
    {
        f32 seconds = SDL_GetTicks() / 1000.0f;
        Transform pose = Entity_GetWorldPose(prop->Handle);

        coroutineData.Prop = prop->Handle;
        coroutineData.Holder = holder->Handle;
        coroutineData.StartTime = seconds;
        coroutineData.StartPosition = pose.Position;
        coroutineData.StartRotation = pose.Rotation;
    }

    Entity_Hierarchy_InsertAsLastChild(prop->Handle, holder->Handle);

    Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, &prop->Rigidbody.BodyType, RigidbodyType_Kinematic);
    Physics_SetVelocity(prop->Rigidbody.Ptr, glm::vec3(0));

    prop->Data.Prop.IsAnimating = true;
    holder->MoveSpeed = 0.0f; // Freeze the Holder until Prop is picked up

    Coroutine_Start(
        STR("Animate Prop"),
        prop->Handle,
        AnimateTakePropCoroutine, &coroutineData,
        Game_TakeProp_AnimateProp
    );
}

void Game_DropProp(EntityHandle holderHandle)
{
    Entity* holder = Entity_Get(holderHandle);
    Assert(holder->Handle != ENTITY_NIL_HANDLE);

    if (holder->HeldProp == ENTITY_NIL_HANDLE)
    {
        return;
    }

    Entity* prop = Entity_Get(holder->HeldProp);
    Assert(prop->Handle != ENTITY_NIL_HANDLE);

    World* world = (World*)g_GameMemory.World;

    Transform pose = Entity_GetWorldPose(prop->Handle);
    Entity_Hierarchy_InsertAsLastChild(prop->Handle, world->Root);

    Physics_Teleport(prop->Rigidbody.Ptr, pose.Position, pose.Rotation);
    Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, &prop->Rigidbody.BodyType, RigidbodyType_Dynamic);
    Physics_UnPause(prop->Rigidbody.Ptr);

    holder->HeldProp = ENTITY_NIL_HANDLE;
    holder->MoveSpeed = ENTITY_MOVE_SPEED_NORMAL;
}

#pragma endregion