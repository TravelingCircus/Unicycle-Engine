#include "Common.h"
#include "Strings.h"

#include <cstring>

String Str_FromCStr(const char* chars)
{
	String out{};
	out.Chars = (char*)chars;
	out.Size = strlen(chars);
	return out;
}

String Str(const char* chars, u64 size)
{
	String out{};
	out.Chars = (char*)chars;
	out.Size = size;
	return out;
}

String Str_Copy(String original, Memory::Arena* arena, u32 startIndex)
{
	String copy{};
	copy.Size = original.Size;
	copy.Chars = (char*)Memory::Arena_Alloc(arena, copy.Size);
	memcpy(copy.Chars, original.Chars, copy.Size);
	return copy;
}

char* Str_ToCStr(String str, Memory::Arena* arena)
{
	char* out = (char*)Memory::Arena_Alloc(arena, str.Size+1);
	memcpy(out, str.Chars, str.Size);
	out[str.Size] = 0;
	return out;
}

String Str_Concat(String left, String right, Memory::Arena* arena)
{
	String out{};
	out.Size = left.Size + right.Size;
	out.Chars = (char*)Memory::Arena_Alloc(arena, out.Size);
	memcpy(out.Chars, left.Chars, left.Size);
	memcpy(out.Chars+left.Size, right.Chars, right.Size);
	return out;
}

void Str_ReplaceInplace(String* str, String from, String to)
{
	Assert(from.Size > 0);
	Assert(from.Size >= to.Size);

	u64 sizeDelta = from.Size - to.Size;
	for (i32 i = 0; i <= str->Size - from.Size; i++)
	{
		bool match = true;
		for (i32 f = 0; f < from.Size; f++)
		{
			//TODO(yarik): Add bounds check
			match = match && str->Chars[i + f] == from.Chars[f];
		}

		if (match)
		{
			for (i32 t = 0; t < to.Size; t++)
			{
				str->Chars[i + t] = to.Chars[t];
			}
			if (sizeDelta > 0)
			{
				for (i32 d = 0; d < (str->Size - i - from.Size); d++)
				{
					str->Chars[i + to.Size + d] = str->Chars[i + from.Size + d];
				}
			}
			str->Size -= sizeDelta;
		}
	}
}

bool Str_ContainsChar(String str, char c)
{
	for (i32 i = 0; i < str.Size; i++)
	{
		if (str.Chars[i] == c) return true;
	}
	return false;
}

i32 Str_Compare(String a, String b)
{
	if (a.Chars == nullptr || b.Chars == nullptr) return false;

	for (i32 i = 0; i < a.Size; i++)
	{
		char diff = b.Chars[i] - a.Chars[i];
		if (diff != 0) return diff; // -1 0 1
	}
	return 0;
}

bool Str_EndsWith(String str, String pattern)
{
	i32 strIndex = str.Size - pattern.Size;
	if (strIndex < 0) return false;
	for (i32 i = 0; i < pattern.Size; i++)
	{
		if (str.Chars[strIndex++] != pattern.Chars[i]) return false;
	}

	return true;
}

i32 Str_FindLast(String str, char c)
{
	i32 last = -1;

	for (i32 i = 0; i < str.Size; i++)
	{
		if (str.Chars[i] == c) last = i;
	}

	return last;
}

String Str_FromU64(u64 num, Memory::Arena* arena)
{
	i32 count = 0;
	u64 numCopy = num;

	do
	{
		count++;
		numCopy /= 10;
	} while (numCopy > 0);

	Assert(count > 0);

	String out{};
	out.Size = count;
	out.Chars = (char*)Memory::Arena_Alloc(arena, count);

	numCopy = num;
	for (i32 i = count; i > 0; i--)
	{
		char c = (numCopy % 10) + 48;
		out.Chars[i-1] = c;
		numCopy /= 10;
	}

	return out;
}

String Str_FromI64(i64 num, Memory::Arena* arena)
{
	i32 count = 0;
	i64 numCopy = num;

	do
	{
		count++;
		numCopy /= 10;
	} while (numCopy != 0);

	Assert(count > 0);

	// Get sign and absolute value from num
	union
	{
		i64 AsSigned;
		u64 AsUnsigned;
	} uni;
	uni.AsSigned = num;

	i32 sign = uni.AsUnsigned >> 63; //NOTE(yarik): 1 - sign, 0 - none
	u64 mask = uni.AsSigned >> 63; //NOTE(yarik): mask = 0000...0000 OR 1111...111

	u64 numAbs = (uni.AsUnsigned ^ mask) + sign; //NOTE(yarik): It allows numAbs to be |-0x8000...0000| without overflow

	// Allocate string
	count += sign;

	String out{};
	out.Size = count;
	out.Chars = (char*)Memory::Arena_Alloc(arena, count);

	// Fill string with characters
	if (sign != 0)
	{
		out.Chars[0] = '-';
	}

	for (i32 i = count; i > sign; i--)
	{
		char c = (numAbs % 10) + 48;
		out.Chars[i-1] = c;
		numAbs /= 10;
	}

	return out;
}