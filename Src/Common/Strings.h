#pragma once
#include "CommonCore.h"
#include "Memory.h"

typedef Buffer String;

struct StringNode
{
	StringNode* Next;
	String String;
};

struct StringList
{
	StringNode* First;
	StringNode* Last;
	u64 NodeCount;
	u64 TotalSize;
};

struct StringJoin
{
	String Prefix;
	String Separator;
	String Postfix;
};

// NOTE(yarik): Example usage: STR("SomeLiteral");
#define STR(stringLiteral) String{ (u64)(sizeof("" stringLiteral) - 1), (u8*)("" stringLiteral) }

// NOTE(yarik): Example usage: printf("Name:" STR_FMT "\n", STR_ARG(name));
#define STR_FMT "%.*s"
#define STR_ARG(s) (u32)((s).Size), (char*)((s).Data)

bool Char_IsUpper(u8 c);
bool Char_IsLower(u8 c);
bool Char_IsAlpha(u8 c);
bool Char_IsDigit(u8 c, u32 base);

String Str(u8*, u64 size);
String Str(const char*, u64 size);
String Str_FromCStr(const char* cstr);
String Str_Range(u8* first, u8* lastExclusive);

String Str_Prefix(String string, u64 size);
String Str_Skip(String string, u64 amount);
String Str_Chop(String string, u64 amount);
String Str_Postfix(String string, u64 size);
String Str_Copy(String original, Arena* arena);
char* Str_ToCStr(String str, Arena* arena = nullptr);
String Str_Concat(String left, String right, Arena* arena = nullptr);
void Str_ReplaceInplace(String* str, String from, String to);
bool Str_ContainsChar(String str, char c);
i32 Str_Compare(String a, String b);
bool Str_EndsWith(String str, String pattern);
bool Str_BeginsWith(String str, String pattern);
i32 Str_FindFirst(String str, char c);
i32 Str_FindLast(String str, char c);

String Str_Format(Arena* arena, char* format, va_list args);
String Str_Format(Arena* arena, char* format, ...);

// outputs formatted memory size ex.: 1.623 GiB
String Str_FormatMemorySize(u64 bytes, Arena* arena = nullptr);

String Str_FromU64(u64 num, Arena* arena = nullptr);
String Str_FromI64(i64 num, Arena* arena = nullptr);
String Str_FromF32(f32 num, u32 precision, Arena* arena = nullptr);
String Str_FromF64(f64 num, u32 precision, Arena* arena = nullptr);

String Str_FromU64InPlace(u64 num, u8* buffer, u64 bufferCapacity);
String Str_FromI64InPlace(i64 num, u8* buffer, u64 bufferCapacity);
String Str_FromF32InPlace(f32 num, u32 precision, u8* buffer, u64 bufferCapacity);
String Str_FromF64InPlace(f64 num, u32 precision, u8* buffer, u64 bufferCapacity);

typedef u32 NumberToHexFlags;
enum NumberToHexFlags_
{
	NumberToHexFlags_None			= 0,
	NumberToHexFlags_PrependPrefix	= BIT(0),
	NumberToHexFlags_PrependZeroes	= BIT(1),
	NumberToHexFlags_CapitalPrefix	= BIT(2),
	NumberToHexFlags_CapitalHexes	= BIT(3),
};

String Str_FromU64ToHex(u64 num, NumberToHexFlags flags, Arena* arena = nullptr);
String Str_FromI64ToHex(i64 num, NumberToHexFlags flags, Arena* arena = nullptr);
String Str_FromF32ToHex(f32 num, NumberToHexFlags flags, Arena* arena = nullptr);
String Str_FromF64ToHex(f64 num, NumberToHexFlags flags, Arena* arena = nullptr);

String Str_FromU64ToHexInPlace(u64 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity);
String Str_FromI64ToHexInPlace(i64 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity);
String Str_FromF32ToHexInPlace(f32 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity);
String Str_FromF64ToHexInPlace(f64 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity);

u64 Str_ToU64(String string);
i64 Str_ToI64(String string);
f32 Str_ToF32(String string);
f64 Str_ToF64(String string);

u64 Str_ToU64FromHex(String string);
i64 Str_ToI64FromHex(String string);
f32 Str_ToF32FromHex(String string);
f64 Str_ToF64FromHex(String string);


StringNode* Str_List_PushNode(StringList* list, StringNode* node);
StringNode* Str_List_PushNodeFront(StringList* list, StringNode* node);
StringNode* Str_List_Push(StringList* list, String string, Arena* arena);
StringNode* Str_List_PushFront(StringList* list, String string, Arena* arena);
StringNode* Str_List_Pop(StringList* list);
StringNode* Str_List_PopFront(StringList* list);


StringList Str_List_Copy(StringList* list, Arena* arena);
void Str_List_ConcatInPlace(StringList* list, StringList* listToPush);


StringList Str_Split(String string, u8* splitChars, u64 splitCharsCount, Arena* arena);
StringList Str_Split(String string, String splitChars, Arena* arena);
String Str_List_Join(StringList* list, StringJoin* join, Arena* arena);