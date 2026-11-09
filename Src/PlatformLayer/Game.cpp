#include "Game.h"
#include "Input.h"
#include "Entity.h"
#include "Assets.h"
#include "Rendering.h"
#include "Physics.h"
#include "Editor.h"
#include "AI.h"
#include "LLM.h"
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

            if (entity->Components & EntityComponent_AI)
            {
                WorldModel_UpdateObservations(entity->Handle);
            }
        }
        break;

        case EntityType_Door:
        {
            entity->Data.Door.OpenPositionOffset = glm::vec3(-2, 0, 0);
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

static void Game_HandlePlayerInteractions(GameMemory* gameMemory, Entity* controlledEntity)
{
    Input* input = (Input*)gameMemory->Input;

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
            && (target->Type == EntityType_Interact || target->Type == EntityType_Prop)
            && target->Handle != controlledEntity->HeldProp)
        {
            distanceToNearest = distance;
            nearestEntity = target;
        }
    }

    if (input->Keys[KEYCODE_G].Pressed)
    {
        if (controlledEntity->HeldProp != ENTITY_NIL_HANDLE)
        {
            Game_DropProp(controlledEntity->Handle);
        }
    }

    if (distanceToNearest <= controlledEntity->InteractionRange)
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
                        Game_InteractWithDoor(door->Handle);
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

        default:
            break;
        }

        if (currentEntity->Components & EntityComponent_AI)
        {
            WorldModel_UpdateObservations(currentEntity->Handle);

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

#pragma region Interactions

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

    Entity* targetDoor = Entity_Get(data->Door);
    if (targetDoor->Handle == ENTITY_NIL_HANDLE)
    {
        // Failed
        return true;
    }

    glm::vec3 targetOffset = targetDoor->Data.Door.IsOpen
        ? targetOffset = targetDoor->Data.Door.OpenPositionOffset
        : targetOffset = -targetDoor->Data.Door.OpenPositionOffset;

    const f32 duration = 2.0f;
    f32 seconds = SDL_GetTicks() / 1000.0f;
    f32 t = (seconds - data->StateChangeStartTime) / duration;

    f32 tt = -2 * t + 2;
    t = t < 0.5
        ? 8 * t * t * t * t
        : 1 - (tt * tt * tt * tt) / 2;

    glm::vec3 startPosition = data->StartingWorldTRS[3];
    glm::vec3 targetPosition = data->StartingWorldTRS * glm::vec4(targetOffset, 1.0f);
    Physics_Teleport(targetDoor->Rigidbody.Ptr,
        glm::mix(startPosition, targetPosition, Min(t, 1.0f)),
        data->StartingWorldRotation);

    if (t >= 0.9995f)
    {
        targetDoor->Data.Door.IsOpen = !targetDoor->Data.Door.IsOpen;
        targetDoor->Data.Door.IsChangingState = false;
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

struct AnimatePropCoroutine
{
    EntityHandle Prop;
    EntityHandle Holder;
    f32 StartTime;
    glm::vec3 StartPosition;
    glm::quat StartRotation;
};

static COROUTINE(Game_TakeProp_AnimateProp)
{
    AnimatePropCoroutine* data = (AnimatePropCoroutine*)dataPtr;

    Entity* prop = Entity_Get(data->Prop);
    Entity* holder = Entity_Get(data->Holder);

    if (prop->Handle == ENTITY_NIL_HANDLE
        || holder->Handle == ENTITY_NIL_HANDLE)
    {
        // Failed
        return true;
    }

    const f32 duration = 2.0f;
    f32 seconds = SDL_GetTicks() / 1000.0f;
    f32 t = (seconds - data->StartTime) / duration;

    glm::vec3 targetPosition = glm::vec3(holder->WorldTRS * glm::vec4(0, 1, -0.5f, 1));

    if (t < 1)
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

    AnimatePropCoroutine coroutineData{};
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
        AnimatePropCoroutine, &coroutineData,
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