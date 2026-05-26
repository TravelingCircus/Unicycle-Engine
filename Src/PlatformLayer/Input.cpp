#include "Input.h"
#include "Platform.h"

extern GameMemory g_GameMemory;

void Input_Init()
{
    Input* input = (Input*)Memory::Arena_Alloc(g_GameMemory.PermanentArena, sizeof(Input));
    g_GameMemory.Input = input;
}

void Input_BeginFrame(glm::vec2 viewportMin)
{
    Input* input = (Input*)g_GameMemory.Input;
    
    for (u32 i = 0; i < KEYCODE_COUNT; i++)
    {
        input->Keys[i].Pressed = false;
        input->Keys[i].Released = false;
    }

    for (u32 i = 0; i < MOUSE_BUTTON_COUNT; i++)
    {
        input->Mouse[i].Pressed = false;
        input->Mouse[i].Released = false;
    }

    input->MouseWheelDeltaVertical = 0.0f;
    input->MouseWheelDeltaHorizontal = 0.0f;

    glm::vec2 previousMousePosition = input->MousePositionRaw;
    SDL_GetMouseState(&input->MousePositionRaw.x, &input->MousePositionRaw.y);
    input->MousePositionDelta = input->MousePositionRaw - previousMousePosition;
    input->MousePosition = input->MousePositionRaw - viewportMin;

    for (u32 i = 0; i < GAMEPAD_BUTTON_COUNT; i++)
    {
        input->Gamepad[i].Pressed = false;
        input->Gamepad[i].Released = false;
    }

    for (u32 i = 0; i < GAMEPAD_AXIS_COUNT; i++)
    {
        input->GamepadAxis[i].Delta = 0.0f;
    }

    input->MoveAxis = glm::vec2(0);
    input->MoveAxis += (f32)input->Keys[KEYCODE_D].Down * glm::vec2(-1,  0);
    input->MoveAxis += (f32)input->Keys[KEYCODE_A].Down * glm::vec2( 1,  0);
    input->MoveAxis += (f32)input->Keys[KEYCODE_W].Down * glm::vec2( 0,  1);
    input->MoveAxis += (f32)input->Keys[KEYCODE_S].Down * glm::vec2( 0, -1);
}

// TODO(nashik) Manually send SDL_EVENT_KEY_UP for all keys on window unfocus.
bool Input_ProcessEvent(SDL_Event* event, bool mouseCaptured, bool keyboardCaptured)
{
    Input* input = (Input*)g_GameMemory.Input;

    switch (event->type)
    {
        // Keyboard
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: // NOTE(yarik) If window unfocused, it doesn't receive SDL_EVENT_KEY_UP
        {
            if (keyboardCaptured) return false;

            input->Keys[event->key.scancode].Pressed = event->key.type == SDL_EVENT_KEY_DOWN;
            input->Keys[event->key.scancode].Released = event->key.type == SDL_EVENT_KEY_UP;
            input->Keys[event->key.scancode].Down = event->key.down;

        } return true;

        // Mouse
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
        {
            if (mouseCaptured) return false;

            input->Mouse[event->button.button-1].Pressed = event->button.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
            input->Mouse[event->button.button-1].Released = event->button.type == SDL_EVENT_MOUSE_BUTTON_UP;
            input->Mouse[event->button.button-1].Down = event->button.down;
        } return true;

        case SDL_EVENT_MOUSE_WHEEL:
        {
            if (mouseCaptured) return false;

            input->MouseWheelDeltaHorizontal = event->wheel.x;
            input->MouseWheelDeltaVertical = event->wheel.y;

            if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
            {
                input->MouseWheelDeltaVertical = -input->MouseWheelDeltaVertical;
            }
        } return true;

        //Gamepad
        case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
        case SDL_EVENT_GAMEPAD_BUTTON_UP:
        {
            input->Gamepad[event->gbutton.button].Pressed = event->key.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
            input->Gamepad[event->gbutton.button].Released = event->key.type == SDL_EVENT_GAMEPAD_BUTTON_UP;
            input->Gamepad[event->gbutton.button].Down = event->key.down;
        } return true;
        case SDL_EVENT_GAMEPAD_AXIS_MOTION:
        {
            f32 oldValue = input->GamepadAxis[event->gaxis.axis].Value;
            input->GamepadAxis[event->gaxis.axis].Value = event->gaxis.value / SDL_JOYSTICK_AXIS_MAX;
            input->GamepadAxis[event->gaxis.axis].Delta = input->GamepadAxis[event->gaxis.axis].Value - oldValue;
        } return true;

        default:
            return false;
    }
}