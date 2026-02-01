#include "Common.h"
#include <SDL3/SDL.h>

Memory::Page PageAllocator;
Memory::Arena* PermanentArena;
Memory::Arena* FrameArena;

static bool _isRunning;

int main(int argc, char* argv[])
{
    Memory::Page_InitInPlace(&PageAllocator, GiB(8), MiB(256));
    Memory::Allocator backingAllocator = Memory::Allocator{};
    backingAllocator.Type = Memory::AllocatorType::Page;
    backingAllocator.Page = &PageAllocator;
    PermanentArena = Memory::Arena_InitAllocator(backingAllocator, MiB(1), Memory::AllocatorFlags::AllowChaining);
    FrameArena = Memory::Arena_InitAllocator(backingAllocator, MiB(1), Memory::AllocatorFlags::None);

    SDL_SetLogPriority(SDL_LOG_CATEGORY_RENDER, SDL_LOG_PRIORITY_VERBOSE);
    SDL_SetAppMetadata("Krisa", "v0.0.1", "com.circus.krisa");
    Assert(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_VIDEO) && "SDL failed to initialize!");

    _isRunning = true;


    SDL_Window* window = SDL_CreateWindow("Krisa", 1024, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);

    {
        while (_isRunning)
        {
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
            }

            Memory::Arena_Clear(FrameArena);
        }
    }

    SDL_DestroyWindow(window);

    SDL_Quit();

    Memory::Page_DisposeAllocator(&PageAllocator);

    return 0;
}