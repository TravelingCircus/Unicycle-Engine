#pragma once
#include <stdint.h>
#include <stdio.h>

#define Glue_(A,B) A##B
#define Glue(A,B) Glue_(A,B)

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

typedef u8  b8;
typedef u16 b16;
typedef u32 b32;
typedef u64 b64;

typedef int8_t i8;
typedef int16_t i16;
typedef int32_t i32;
typedef int64_t i64;

typedef float f32;
typedef double f64;

#define BIT(bit) (1 << (bit))
#define BIT_SET(num, bit) (num) = (num) | (1 << (bit))
#define BIT_CLEAR(num, bit) (num) = (num) & (~(1 << (bit)))
#define BIT_TOGGLE(num, bit) (num) = (num) ^ (1 << (bit))
#define HAS_BIT(num, bit) (((num) & (1 << (bit))) == (1 << (bit)))

#define FLAGS_SET(num, flags) (num) = (num) | (flags)
#define FLAGS_CLEAR(num, flags) (num) = (num) & (~(flags))
#define FLAGS_TOGGLE(num, flags) (num) = (num) ^ (flags)
#define HAS_FLAGS(num, flags) (((num) & (flags)) == (flags))

#define KiB(x) ((u64)x << (u64)10)
#define MiB(x) ((u64)x << (u64)20)
#define GiB(x) ((u64)x << (u64)30)

#define PI32 3.1415926535897f

//////////////////////////////////////////////////
// NOTE(yarik): Clamp, Min, Max

#define Max(x, y) (((x) > (y)) ? (x) : (y))
#define Min(x, y) (((x) < (y)) ? (x) : (y))
#define Clamp(min, x, max) (((x) < (min)) ? (min) : ((x) > (max)) ? (max) : (x))

#define RoundUpToMultiple(x, y) (((x + y-1)/y)*y)
#define IsPowerOfTwo(x) (x != 0 && (x & (x - 1)) == 0)

//////////////////////////////////////////////////
// NOTE(yarik): For-Loop Construct Macros

#define EachIndex(it, count) (u64 it = 0; it < (count); it += 1)
#define EachNode_N(it, T, first, next) (T *it = first; it != nullptr; it = it->next)
#define EachNode(it, T, first) EachNode_N(it, T, first, Next)

//////////////////////////////////////////////////
// NOTE(yarik): Memory Operation Macros

#define MemoryCopy(dst, src, size)	memcpy((dst), (src), (size)) // CONSIDER(yarik): Replace memcpy() with memmove()
#define MemorySet(dst, value, size) memset((dst), (value), (size))
#define MemoryCompare(a, b, size)	memcmp((a), (b), (size))

#define MemoryZero(dst, size)		memset((dst), 0, (size))
#define MemoryZeroStruct(structPtr)	MemoryZero((structPtr), sizeof(*(structPtr)))

#define MemoryMatch(a, b, size)		(MemoryCompare((a), (b), (size)) == 0)

//////////////////////////////////////////////////
// NOTE(yarik): Asserts

// NOTE(yarik): __debugbreak is for MSVC only
#define Trap() __debugbreak() //asm int 3

static void ReportAssertionFailure(const char* expr, const char* fileName, u32 lineNumber)
{
	fflush(stdout);
	fprintf(stderr, "\nAssertion failed:\n\tExpression: %s\n\tFile: %s\n\tLine: %u\n", expr, fileName, lineNumber);
	fflush(stderr);
}

#define AssertAlways(expr) do { if(!(expr)) { ReportAssertionFailure(#expr, __FILE__, __LINE__); Trap(); } } while (0)

#if ASSERTIONS_ENABLED
	#define Assert(expr) AssertAlways(expr)
#else
	#define Assert(expr) (void)(expr)
#endif

#define StaticAssertExpr(expr) (void)sizeof(u8[(expr)?1:-1])
#define StaticAssert(expr, ID) static u8 Glue(ID, __LINE__)[(expr)?1:-1]


//////////////////////////////////////////////////
// NOTE(yarik): Linked List Macros (definetely --not-- stolen from https://github.com/EpicGames/raddebugger/blob/master/src/base/base_core.h)

#define CheckNil(nil, p) ((p) == 0 || (p) == (nil))
#define SetNil(nil, p) ((p) = (nil))

// NOTE(yarik): Singly-Linked, Doubly-Headed Lists (Queues)
#define SLLQueuePush_NZ(nil, first, last, node, next) \
	(CheckNil(nil, first)) \
		? ((first) = (last) = (node), SetNil(nil, (node)->next)) \
		: ((last)->next = (node), (last) = (node), SetNil(nil, (node)->next))

#define SLLQueuePushFront_NZ(nil, first, last, node, next) \
	(CheckNil(nil, first)) \
		? ((first) = (last) = (node), SetNil(nil, (node)->next)) \
		: ((node)->next = (first), (first) = (node))

#define SLLQueuePop_NZ(nil, first, last, next) \
	((first) == (last)) \
		? (SetNil(nil, (first)), SetNil(nil, (last))) \
		: ((first) = (first)->next)

// NOTE(yarik): Singly-Linked, Singly-Headed Lists (Stacks)
#define SLLStackPush_N(first, node, next) ((node)->next = (first), (first) = (node))
#define SLLStackPop_N(first, next) ((first) = (first)->next)

// NOTE(yarik): Doubly-Linked-Lists
#define DLLInsert_NPZ(nil, first, last, prevNode, node, next, prev) \
	(CheckNil(nil, first) \
		? ((first) = (last) = (node), SetNil(nil, (node)->next), SetNil(nil, (node)->prev))\
		: CheckNil(nil, prevNode) \
			? ((node)->next = (first), (first)->prev = (node), (first) = (node), SetNil(nil, (node)->prev)) \
			: ((prevNode) == (last)) \
				? ((last)->next = (node), (node)->prev = (last), (last) = (node), SetNil(nil, (node)->next)) \
				: (((!CheckNil(nil, prevNode) && CheckNil(nil, (prevNode)->next)) ? (0) : ((prevNode)->next->prev = (node))), \
					((node)->next = (prevNode)->next), ((prevNode)->next = (node)), ((node)->prev = (prevNode))))

#define DLLPushBack_NPZ(nil, first, last, node, next, prev) DLLInsert_NPZ(nil, first, last, last, node, next, prev)

#define DLLPushFront_NPZ(nil, first, last, node, next, prev) DLLInsert_NPZ(nil, last, first, first, node, prev, next)

#define DLLRemove_NPZ(nil, first, last, node, next, prev) \
	(((node) == (first) ? (first) = (node)->next : (0)), \
	((node) == (last) ? (last) = (last)->prev : (0)), \
	(CheckNil(nil, (node)->prev) \
		? (0) \
		: ((node)->prev->next = (node)->next)), \
	(CheckNil(nil, (node)->next) \
		? (0) \
		: ((node)->next->prev = (node)->prev)))


// NOTE(yarik): Singly-Linked, Doubly-Headed List Helpers
#define SLLQueuePush_N(first, last, node, next) SLLQueuePush_NZ(nullptr, first, last, node, next)
#define SLLQueuePushFront_N(first, last, node, next) SLLQueuePushFront_NZ(nullptr, first, last, node, next)
#define SLLQueuePop_N(first, last, next) SLLQueuePop_NZ(nullptr, first, last, next)
#define SLLQueuePush(first, last, node) SLLQueuePush_NZ(nullptr, first, last, node, Next)
#define SLLQueuePushFront(first, last, node) SLLQueuePushFront_NZ(nullptr, first, last, node, Next)
#define SLLQueuePop(first, last) SLLQueuePop_NZ(nullptr, first, last, Next)

// NOTE(yarik): Singly-Linked, Singly-Headed Lists Helpers
#define SLLStackPush(first, node) SLLStackPush_N(first, node, Next)
#define SLLStackPop(first) SLLStackPop_N(first, Next)

// NOTE(yarik): Doubly-Linked-List Helpers
#define DLLInsert_NP(first, last, prevNode, node, next, prev) DLLInsert_NPZ(0,first, last, prevNode, node, next, prev)
#define DLLPushBack_NP(first, last, node, next, prev) DLLPushBack_NPZ(0, first, last, node, next, prev)
#define DLLPushFront_NP(first, last, node, next, prev) DLLPushFront_NPZ(0, first, last, node, next, prev)
#define DLLRemove_NP(first, last, node, next, prev) DLLRemove_NPZ(0, first, last, node, next, prev)
#define DLLInsert(first, last, prevNode, node) DLLInsert_NPZ(0, first, last, prevNode, node, Next, Prev)
#define DLLPushBack(first, last, node) DLLPushBack_NPZ(0, first, last, node, Next, Prev)
#define DLLPushFront(first, last, node) DLLPushFront_NPZ(0, first, last, node, Next, Prev)
#define DLLRemove(first, last, node) DLLRemove_NPZ(0, first, last, node, Next, Prev)

//////////////////////////////////////////////////
// NOTE(yarik): Structs, Hashes & The Rest

struct Buffer
{
	u64 Size;
	u8* Data;
};

// NOTE(yarik): Includes reverses for uppercase and lowercase hex.
extern u8 g_IntegerSymbolReverse[128];

constexpr u64 Hash(const char* str, u64 size) //64-bit FNV-1a hash
{
	u64 hash = 14695981039346656037ULL;
	for (u64 i = 0; i < size; i++)
	{
		hash ^= (u8)(str[i]);
		hash *= 1099511628211ULL;
	}
	return hash;
}

template <u64 N>
constexpr u64 Hash(const char(&str)[N])
{
	return Hash(str, N - 1);
}

constexpr u64 Hash(u8* data, u64 size)
{
	return Hash((const char*)data, size);
}

constexpr u64 Hash(Buffer buffer)
{
	return Hash((const char*)buffer.Data, buffer.Size);
}