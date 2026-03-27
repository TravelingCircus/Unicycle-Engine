#include "Common.h"
#pragma once

struct String //NOTE non null-terminated ascii
{
	char* Chars;
	u64 Size;
};

// NOTE(yarik): Example usage: printf("Name:"STR_FMT"\n", STR_ARG(name));
#define STR_FMT "%.*s"
#define STR_ARG(s) (s).Size, (s).Chars

String Str(const char*, u64 size);
String Str_FromCStr(const char*);
String Str_Copy(String original, Memory::Arena* arena, u32 startIndex = 0);
char* Str_ToCStr(String str, Memory::Arena* arena);
String Str_Concat(String left, String right, Memory::Arena* arena);
void Str_ReplaceInplace(String* str, String from, String to);
bool Str_ContainsChar(String str, char c);
i32 Str_Compare(String a, String b);
bool Str_EndsWith(String str, String pattern);
i32 Str_FindLast(String str, char c);
String Str_FromU64(u64 num, Memory::Arena* arena);
String Str_FromI64(i64 num, Memory::Arena* arena);