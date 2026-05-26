#include "Common.h"
#include "Memory.h"

#include <Windows.h> //NOTE windows specific
#include <Memoryapi.h> //NOTE(nashik) windows specific

namespace Memory
{

    u8* Alloc(Allocator allocator, u64 size)
    {
        switch (allocator.Type)
        {
            case AllocatorType::Arena:
                return Arena_Alloc(allocator.Arena, size, nullptr);
            case AllocatorType::Heap:
                return Heap_Alloc(allocator.Heap, size);
            case AllocatorType::Pool:
                return Pool_Alloc(allocator.Pool, size);
            case AllocatorType::Page:
                return Page_Alloc(allocator.Page, size);
            default:
            {
                Assert(false && "Unsupported allocator type");
                return nullptr;
            }
        }
    }

    void Free(Allocator allocator, void* pointer)
    {
        switch (allocator.Type)
        {
            case AllocatorType::Arena:
                break;
            case AllocatorType::Heap:
                Heap_Free(allocator.Heap, pointer);
                break;
            case AllocatorType::Pool:
                Pool_Free(allocator.Pool, pointer);
                break;
            case AllocatorType::Page:
                Page_Free(allocator.Page, pointer);
                break;
            default:
            {
                Assert(false && "Free isn't supporterd for this allocator type");
            }
        }
    }

    Allocator Wrap(AllocatorType::Enum type, void* ptr)
    {
        Allocator allocator{};
        allocator.Type = type;
        switch (type)
        {
            case AllocatorType::Arena: allocator.Arena = (Arena*)ptr; break;
            case AllocatorType::Heap: allocator.Heap = (Heap*)ptr; break;
            case AllocatorType::Pool: allocator.Pool = (Pool*)ptr; break;
            case AllocatorType::Page: allocator.Page = (Page*)ptr; break;
            default: Assert(false && "Unsupported allcator type!");
        }
        return allocator;
    }

#pragma region Arena

    Arena* Arena_InitAllocator(Allocator backingAllocator, u64 size, AllocatorFlags::Enum flags)
    {
        Assert(backingAllocator.Type != AllocatorType::Invalid);
        Assert(size > 0);

        u64 totalSize = size + sizeof(Arena);
        u8* memory = Alloc(backingAllocator, totalSize);
        Assert(memory != nullptr);

        Arena* arena = (Arena*)(memory);
        Arena_InitInPlace(arena, memory+sizeof(Arena), size, flags);
        arena->BackingAllocator = backingAllocator;

        return arena;
    }

    void Arena_InitInPlace(Arena* arena, u8* base, u64 size, AllocatorFlags::Enum flags)
    {
        *arena = Arena{};
        arena->Size = size;
        arena->Base = base;
        arena->Flags = flags;
    }

    u8* Arena_Alloc(Arena* allocator, u64 size, Marker* marker)
    {
        Assert(allocator != nullptr && "Passed a null allocator! Backing allocator might be out of memory.");
        Assert(size < allocator->Size && "Requested size out of range!");

        if (size < 1) return nullptr;

        u64 afterAlloc = allocator->Allocated + size;
        bool canFit = afterAlloc <= allocator->Size;

        if (canFit)
        {
            u8* out = allocator->Base + allocator->Allocated;
            if (marker != nullptr) *marker = out;

            Assert(out >= allocator->Base && (out + size) < (allocator->Base + allocator->Size));

            allocator->Allocated = afterAlloc;
            return out;
        }
        else
        {
            if (HAS_FLAG(allocator->Flags, AllocatorFlags::AllowChaining))
            {
                if (allocator->Next == nullptr)
                {
                    allocator->Next = Arena_InitAllocator(
                        allocator->BackingAllocator,
                        allocator->Size,
                        allocator->Flags);
                    Assert(allocator->Next != nullptr);
                }
                return Arena_Alloc(allocator->Next, size, marker);
            }
            else
            {
                Assert(false && "Arena allocator can't allocate requested size. Chaining isn't allowed");
            }
        }
    }

    u8* Arena_AllocWithoutMarker(Arena* allocator, u64 size)
    {
        return Arena_Alloc(allocator, size, nullptr);
    }

    void Arena_FreeUnsafe(Arena* allocator, void* ptr)
    {
        if (ptr)
        {
            Marker marker = *(Marker*)ptr;
            Arena_Free(allocator, marker);
        }
    }

    void Arena_Free(Arena* allocator, Marker marker)
    {
        Assert(allocator != nullptr && "Passed a null allocator!");

        bool inRange =
            marker >= allocator->Base
            && marker < allocator->Base + allocator->Size;

        if (inRange)
        {
            allocator->Allocated = marker - allocator->Base;

            if (allocator->Next != nullptr)
            {
                Assert(false && "FIXME: Arena_Free()");
                Arena* next = allocator->Next;
                while (next != nullptr)
                {
                    void* memory = allocator->Base;
                    next = allocator->Next;
                    //FIXME(yarik): Will free original allocator
                    Free(allocator->BackingAllocator, memory);
                }
            }
        }
        else
        {
            if (allocator->Next != nullptr) Arena_Free(allocator->Next, marker);
        }
    }

    void Arena_Clear(Arena* allocator)
    {
        Arena_Free(allocator, allocator->Base);
    }

    Marker Arena_Marker(Arena* allocator)
    {
        return allocator->Base + allocator->Allocated;
    }

#pragma endregion

#pragma region Heap

    static void Heap_InsertBlock(HeapBlock* previous, HeapBlock* block)
    {
        block->Previous = previous;
        block->Next = previous->Next;

        block->Next->Previous = block;
        block->Previous->Next = block;
    }

    static void Heap_RemoveBlock(HeapBlock* block)
    {
        block->Next->Previous = block->Previous;
        block->Previous->Next = block->Next;
    }

    static HeapBlock* Heap_FindBlock(Heap* allocator, u64 size)
    {
        Assert((void*)&allocator->Sentinel != nullptr);

        for (HeapBlock* block = allocator->Sentinel.Next; block != &allocator->Sentinel; block = block->Next)
        {
            const bool acceptable =
                !(block->Flags & HeapBlockFlags::IsAllocated)
                && block->Size >= size;

            if (acceptable) return block;
        }

        return nullptr;
    }

    static bool Heap_MergeBlocks(Heap* allocator, HeapBlock* first, HeapBlock* second)
    {
        Assert((void*)&allocator->Sentinel != nullptr);
        Assert(first != second);
        Assert(first != nullptr);
        Assert(second != nullptr);

        bool mergeIsPossible =
            first != &allocator->Sentinel
            && second != &allocator->Sentinel
            && !(first->Flags & HeapBlockFlags::IsAllocated)
            && !(second->Flags & HeapBlockFlags::IsAllocated)
            && (uintptr_t)first + sizeof(HeapBlock) + first->Size == (uintptr_t)second;

        if (mergeIsPossible)
        {
            first->Size += sizeof(HeapBlock) + second->Size;
            Heap_RemoveBlock(second);
            return true;
        }

        return false;
    }

    u8* Heap_Alloc(Heap* allocator, u64 size, u32 alignment)
    {
        Assert(alignment > 0 && IsPowerOfTwo(alignment) && alignment <= 128);

        HeapBlock* block = Heap_FindBlock(allocator, size + alignment);
        if (block == nullptr) return nullptr;

        const size_t remainder = block->Size - (size + alignment);
        if (remainder > allocator->MinBlockSize + sizeof(HeapBlock))
        {
            block->Size -= remainder;

            const uintptr_t splitBlockStart = (uintptr_t)block + sizeof(HeapBlock) + block->Size;
            HeapBlock* splitBlock = (HeapBlock*)splitBlockStart;
            *splitBlock = HeapBlock{};
            splitBlock->Flags = (HeapBlockFlags::Enum)0;
            splitBlock->Size = remainder - sizeof(HeapBlock);
            Heap_InsertBlock(block, splitBlock);
        }

        block->Flags = (HeapBlockFlags::Enum)(block->Flags | HeapBlockFlags::IsAllocated);
        
        uintptr_t mask = alignment - 1;
        u8* pointer = (u8*)(((uintptr_t)block + sizeof(HeapBlock) + 1 + mask) & ~mask);
        u8 padding = (u8)(pointer - ((uintptr_t)block + sizeof(HeapBlock)));
        pointer[-1] = padding;

        return pointer;
    }

    void Heap_Free(Heap* allocator, void* pointer)
    {
        if (pointer == nullptr) return;

        u8 padding = ((u8*)pointer)[-1];
        HeapBlock* block = (HeapBlock*)((uintptr_t)pointer - (sizeof(HeapBlock) + padding));
        block->Flags = (HeapBlockFlags::Enum)(block->Flags & ~HeapBlockFlags::IsAllocated);

        HeapBlock* previousBlock = block->Previous;
        if (Heap_MergeBlocks(allocator, previousBlock, block))
        {
            block = previousBlock;
        }

        Heap_MergeBlocks(allocator, block, block->Next);
    }

    Heap* Heap_InitAllocator(Allocator backingAllocator, u64 size, u64 minBlockSize)
    {
        Assert(size > 0);
        Assert(minBlockSize > 0);

        u8* memory = Alloc(backingAllocator, size + sizeof(Heap));
        Assert(memory != nullptr);

        Heap* heap = (Heap*)memory;
        Heap_InitInPlace(heap, memory + sizeof(Heap), size, minBlockSize);
        heap->BackingAllocator = backingAllocator;
        return heap;
    }

    void Heap_InitInPlace(Heap* heap, u8* base, u64 size, u64 minBlockSize)
    {
        *heap = Heap{};
        heap->Size = size;
        heap->Base = base;
        heap->MinBlockSize = minBlockSize;

        heap->Sentinel = HeapBlock{};
        heap->Sentinel.Flags = (HeapBlockFlags::Enum)0;
        heap->Sentinel.Size = 0;
        heap->Sentinel.Previous = &heap->Sentinel;
        heap->Sentinel.Next = &heap->Sentinel;

        HeapBlock* firstBlock = (HeapBlock*)base;
        firstBlock->Flags = (HeapBlockFlags::Enum)0;
        firstBlock->Size = size - sizeof(HeapBlock);
        Heap_InsertBlock(&heap->Sentinel, firstBlock);
    }

#pragma endregion

#pragma region Pool

    Pool* Pool_InitAllocator(Allocator backingAllocator, u64 chunkSize, u64 chunkCount, AllocatorFlags::Enum flags)
    {
        Assert(chunkSize > sizeof(void*));
        Assert(chunkCount > 0);

        u8* buffer = Memory::Alloc(backingAllocator, sizeof(Pool) + (chunkSize * chunkCount));

        Pool* out = (Pool*)buffer;
        out->Base = buffer + sizeof(Pool);
        out->ChunkCount = chunkCount;
        out->ChunkSize = chunkSize;
        out->BackingAllocator = backingAllocator;
        out->Flags = flags;
        out->Head = out->Base;

        Pool_Clear(out);

        return out;
    }

    u8* Pool_Alloc(Pool* allocator, u64 size)
    {
        Assert(size <= allocator->ChunkSize);

#pragma region chaining
        if (allocator->Head == nullptr) // out of size in this pool
        {
            if (!HAS_BIT(allocator->Flags, AllocatorFlags::AllowChaining))
            {
                Assert(false && "Pool out of chunks!");
                return nullptr;
            }

            if (allocator->Next == nullptr)
            {
                allocator->Next = Pool_InitAllocator(
                    allocator->BackingAllocator,
                    allocator->ChunkSize,
                    allocator->ChunkCount,
                    allocator->Flags);

                if (allocator->Next == nullptr)
                {
                    Assert(false && "Failed to chain allocators!");
                    return nullptr;
                }
            }

            return Pool_Alloc(allocator->Next, size);
        }
#pragma endregion

        u8* allocatedChunk = allocator->Head;

        const uintptr_t next = *((uintptr_t*)allocator->Head);
        allocator->Head = (u8*)next;

        return allocatedChunk;
    }

    void Pool_Free(Pool* allocator, void* chunkPointer)
    {
        Assert(chunkPointer != nullptr && "Deallocating null pointer");

        bool inBounds = (u64)chunkPointer >= (u64)allocator->Base
            && (u64)chunkPointer < (u64)allocator->Base + (allocator->ChunkCount * allocator->ChunkSize);

        if (!inBounds)
        {
            if (allocator->Next != nullptr)
            {
                Pool_Free(allocator->Next, chunkPointer);
                return;
            }
            Assert(false && "Given chunk wasn't allocated from this allocator!")
        }

        uintptr_t* newHead = (uintptr_t*)chunkPointer;
        *newHead = (uintptr_t)allocator->Head;
        allocator->Head = (u8*)newHead;
    }

    void Pool_Clear(Pool* allocator)
    {
        Pool* pool = allocator->Next;
        while (pool != nullptr)
        {
            Pool* temp = pool;
            pool = pool->Next;
            Memory::Free(allocator->BackingAllocator, temp);
        }

        for (int i = allocator->ChunkCount - 1; i >= 0; i--)
        {
            uintptr_t* chunkPointer = (uintptr_t*)((uintptr_t)allocator->Base + (i * allocator->ChunkSize));

            *chunkPointer = i == allocator->ChunkCount - 1
                ? (uintptr_t) nullptr
                : (uintptr_t) chunkPointer + allocator->ChunkSize;
        }
    }

#pragma endregion

#pragma region Page

    void Page_InitInPlace(Page* allocator, u64 reservedSize, u64 initialCommitSize) //NOTE(nashik) windows specific
    {
        void* base = VirtualAlloc( //NOTE(nashik) windows specific
            nullptr,
            reservedSize,
            MEM_RESERVE,
            PAGE_READWRITE);
        Assert(base != nullptr);

        base = VirtualAlloc(        //NOTE(nashik) windows specific
            base,
            initialCommitSize,
            MEM_COMMIT,
            PAGE_READWRITE);
        Assert(base != nullptr);

        *allocator = Page{};
        allocator->Reserved = reservedSize;
        allocator->Base = (u8*)base;
        allocator->Commited = initialCommitSize;

        SYSTEM_INFO systemInfo{ 0 };                //NOTE(nashik) windows specific
        GetSystemInfo(&systemInfo);                 //NOTE(nashik) windows specific
        allocator->PageSize = systemInfo.dwPageSize;       //NOTE(nashik) windows specific

        Heap_InitInPlace(&allocator->Heap, allocator->Base, allocator->Commited, allocator->PageSize);
        Assert(allocator->Commited == allocator->Heap.Size);
    }

    bool Page_DisposeAllocator(Page* pageAllocator) //NOTE(nashik) windows specific
    {
        bool freed = VirtualFree( //NOTE(nashik) windows specific
            pageAllocator->Base,
            0,
            MEM_RELEASE);
        Assert(freed);

        *pageAllocator = { 0 };
        return true;
    }

    u8* Page_Alloc(Page* allocator, u64 size, u32 alignment) //NOTE(nashik) windows specific
    {
        Assert(alignment > 0);

        u8* memory = Heap_Alloc(&allocator->Heap, size, alignment);
        if (memory != nullptr) return memory;

        u64 oldHeapSize = allocator->Heap.Size;
        u64 expandSize = RoundUpToMultiple(size + sizeof(HeapBlock) + (alignment-1), allocator->PageSize);

        void* result = VirtualAlloc( //NOTE(nashik) windows specific
            allocator->Base + allocator->Commited,
            expandSize,
            MEM_COMMIT,
            PAGE_READWRITE);
        Assert(result != nullptr);
        allocator->Commited += expandSize;
        allocator->Heap.Size = allocator->Commited;

        HeapBlock* newBlock = (HeapBlock*)(allocator->Base + oldHeapSize);
        *newBlock = HeapBlock{ 0 };
        newBlock->Size = expandSize - sizeof(HeapBlock);

        HeapBlock* sentinel = &allocator->Heap.Sentinel;
        Heap_InsertBlock(sentinel->Previous, newBlock);

        u8* out = Heap_Alloc(&allocator->Heap, size, alignment);
        Assert(out != nullptr);
        return out;
    }

    void Page_Free(Page* allocator, void* pointer)
    {
        Heap_Free(&allocator->Heap, pointer);
    }

#pragma endregion

}