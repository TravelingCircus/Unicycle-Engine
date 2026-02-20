#pragma once
#include "Common.h"

namespace Memory
{

    struct AllocatorType
    {
        enum Enum
        {
            Invalid = 0,
            Arena,
            Heap,
            Pool,
            Page
        };
    };

    struct AllocatorFlags
    {
        enum Enum
        {
            None = 0,
            AllowChaining = Bit(0),
        };
    };

    struct Arena;
    struct Heap;
    struct Pool;
    struct Page;

    struct Allocator
    {
        AllocatorType::Enum Type;
        union
        {
            Arena* Arena;
            Heap* Heap;
            Pool* Pool;
            Page* Page;
        };
    };

    Allocator Wrap(AllocatorType::Enum type, void* ptr);

    u8* Alloc(Allocator allocator, u64 size);
    void Free(Allocator allocator, void* pointer);

#pragma region Arena

    typedef u8* Marker;

    struct Arena
    {
        u8* Base;
        u64 Size; //NOTE Does NOT include header size
        u64 Allocated;

        AllocatorFlags::Enum Flags;
        Arena* Next;
        Allocator BackingAllocator;
    };

    Arena* Arena_InitAllocator(Allocator backingAllocator, u64 size, AllocatorFlags::Enum flags);
    void Arena_InitInPlace(Arena* arena, u8* base, u64 size, AllocatorFlags::Enum flags);
    u8* Arena_Alloc(Arena* allocator, u64 size, Marker* marker = nullptr);
    u8* Arena_AllocWithoutMarker(Arena* allocator, u64 size);
    void Arena_FreeUnsafe(Arena* allocator, void* ptr);
    void Arena_Free(Arena* allocator, Marker marker);
    void Arena_Clear(Arena* allocator);
    Marker Arena_Marker(Arena* allocator);

#pragma endregion

#pragma region Heap

    struct HeapBlockFlags
    {
        enum Enum
        {
            IsAllocated = Bit(0),
        };
    };

    struct HeapBlock
    {
        HeapBlock* Previous;
        HeapBlock* Next;

        u32 Size; //NOTE(nashik): does NOT include header size
        HeapBlockFlags::Enum Flags;
    };

    struct Heap
    {
        HeapBlock Sentinel;
        u8* Base;
        u64 Size;
        u64 MinBlockSize;

        AllocatorFlags::Enum Flags;
        Heap* Next;
        Allocator BackingAllocator;
    };

    Heap* Heap_InitAllocator(Allocator backingAllocator, u64 size, u64 minBlockSize);
    void Heap_InitInPlace(Heap* heap, u8* base, u64 size, u64 minBlockSize);
    u8* Heap_Alloc(Heap* allocator, u64 size, u32 alignment = 1);
    void Heap_Free(Heap* allocator, void* pointer);

#pragma endregion

#pragma region Pool

    struct Pool
    {
        u8* Base;
        u64 ChunkCount;
        u64 ChunkSize;
        u8* Head;

        Pool* Next;

        Allocator BackingAllocator;
        AllocatorFlags::Enum Flags;
    };

    Pool* Pool_InitAllocator(Allocator backingAllocator, u64 chunkSize, u64 chunkCount, AllocatorFlags::Enum flags = AllocatorFlags::None);
    u8* Pool_Alloc(Pool* allocator, u64 size);
    void Pool_Free(Pool* allocator, void* chunkPointer);
    void Pool_Clear(Pool* allocator);

#pragma endregion

#pragma region Page

    struct Page
    {
        u8* Base;
        u64 Reserved;
        u64 Commited;
        Heap Heap;
        u64 PageSize;
    };

    void Page_InitInPlace(Page* allocator, u64 reservedSize, u64 initialCommitSize);
    bool Page_DisposeAllocator(Page* pageAllocator);
    u8* Page_Alloc(Page* allocator, u64 size, u32 alignment = 1);
    void Page_Free(Page* allocator, void* pointer);

#pragma endregion

}