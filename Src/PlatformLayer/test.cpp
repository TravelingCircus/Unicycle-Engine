#include "test.h"
#include "Common.h"
#include <SDL3/SDL.h>
#include <windows.h>

Memory::Page PageAllocator;
Memory::Arena* PermanentArena;
Memory::Arena* FrameArena;

static GameCode _gameCode;

static bool _isRunning;

FILETIME Win32GetLastWriteTime(const char* fileName)
{
    FILETIME lastWriteTime = {};

    WIN32_FIND_DATAA findData;
    HANDLE findHandle = FindFirstFileA(fileName, &findData);
    if (findHandle != INVALID_HANDLE_VALUE)
    {
        lastWriteTime = findData.ftLastWriteTime;
        FindClose(findHandle);
    }

    return (lastWriteTime);
}

void Win32LoadGameCode(UniIO::Path sourceDllPath, UniIO::Path tempDllPath, Memory::Arena* arena, GameCode* gameCode)
{
    Memory::Marker marker = Memory::Arena_Marker(arena);
    const char* sourceDllPathCStr = Str_ToCStr(sourceDllPath.Path, arena);
    const char* tempDllPathCStr = Str_ToCStr(tempDllPath.Path, arena);

    FILETIME lastWriteTime = Win32GetLastWriteTime(sourceDllPathCStr);

    CopyFileA(sourceDllPathCStr, tempDllPathCStr, FALSE);

    HMODULE handle = LoadLibraryA(tempDllPathCStr);
    Assert(handle && "Failed to load Game Code Dll");

    gameCode->DllHandle = handle;
    gameCode->DllLastWriteTime = lastWriteTime;
    gameCode->SourceDllPath = sourceDllPath;
    gameCode->TempDllPath = tempDllPath;
    
    gameCode->UpdateGame = (void(*)())GetProcAddress(handle, "UpdateGame");
    
    Memory::Arena_Free(arena, marker);
}

int main(int argc, char* argv[])
{
    Memory::Page_InitInPlace(&PageAllocator, GiB(8), MiB(256));
    Memory::Allocator backingAllocator = Memory::Allocator{};
    backingAllocator.Type = Memory::AllocatorType::Page;
    backingAllocator.Page = &PageAllocator;
    PermanentArena = Memory::Arena_InitAllocator(backingAllocator, MiB(128), Memory::AllocatorFlags::AllowChaining);
    FrameArena = Memory::Arena_InitAllocator(backingAllocator, MiB(16), Memory::AllocatorFlags::None);

    // Load Game Code
    {
        UniIO::Path sourceDllPath = UniIO::Path_Format(Str_FromCStr("./Game.dll"), PermanentArena);
        UniIO::Path tempDllPath = UniIO::Path_Format(Str_FromCStr("./Game_Temp.dll"), PermanentArena);

        _gameCode = {};
        Win32LoadGameCode(sourceDllPath, tempDllPath, FrameArena, &_gameCode);
    }

    SDL_SetLogPriority(SDL_LOG_CATEGORY_RENDER, SDL_LOG_PRIORITY_VERBOSE);
    SDL_SetAppMetadata("Krisa", "v0.0.1", "com.circus.krisa");
    Assert(SDL_Init(SDL_INIT_EVENTS | SDL_INIT_VIDEO) && "SDL failed to initialize!");

    _isRunning = true;


    SDL_Window* window = SDL_CreateWindow("Krisa", 1024, 720, SDL_WINDOW_RESIZABLE | SDL_WINDOW_VULKAN);

    {
        while (_isRunning)
        {
            /*
            FILETIME dllWriteTime = GameCode->DllLastWriteTime;
            FILETIME newDllWriteTime = Win32GetLastWriteTime(sourceDllPath);
            if (CompareFileTime(&newDllWriteTime, &dllWriteTime) != 0)
            {

            }
            */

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

            _gameCode.UpdateGame();

            Memory::Arena_Clear(FrameArena);
        }
    }

    FreeLibrary(_gameCode.DllHandle);
    _gameCode.DllHandle = 0;

    SDL_DestroyWindow(window);

    SDL_Quit();

    Memory::Page_DisposeAllocator(&PageAllocator);

    return 0;
}