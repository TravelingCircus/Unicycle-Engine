#include "Common.h"
#include "Strings.h"

#include "Platform.h"

#include <stdarg.h>
#include <string.h>
#include <math.h>

extern GameMemory g_GameMemory;


bool Char_IsUpper(u8 c)
{
	return ('A' <= c && c <= 'Z');
}

bool Char_IsLower(u8 c)
{
	return ('a' <= c && c <= 'z');
}

bool Char_IsAlpha(u8 c)
{
	return (Char_IsUpper(c) || Char_IsLower(c));
}


String Str(u8* data, u64 size)
{
	String out{};
	out.Size = size;
	out.Data = data;
	return out;
}

String Str(const char* chars, u64 size)
{
	String out{};
	out.Size = size;
	out.Data = (u8*)chars;
	return out;
}

String Str_FromCStr(const char* chars)
{
	String out{};
	out.Size = strlen(chars);
	out.Data = (u8*)chars;
	return out;
}

String Str_Range(u8* first, u8* lastExclusive)
{
	String out = String{};
	out.Data = first;
	out.Size = (u64)(lastExclusive - first);
	return out;
}

String Str_Copy(String original, Arena* arena)
{
	String copy{};
	if (original.Size > 0 && original.Data != nullptr)
	{
		copy.Size = original.Size;
		copy.Data = ALLOC(arena, u8, copy.Size);
		memcpy(copy.Data, original.Data, copy.Size);
	}
	return copy;
}

String Str_Prefix(String string, u64 size)
{
	string.Size = Min(size, string.Size);
	return string;
}

String Str_Skip(String string, u64 amount)
{
	amount = Min(amount, string.Size);
	string.Data += amount;
	string.Size -= amount;
	return string;
}

String Str_Chop(String string, u64 amount)
{
	amount = Min(amount, string.Size);
	string.Size -= amount;
	return string;
}

String Str_Postfix(String string, u64 size)
{
	size = Min(size, string.Size);
	string.Data = string.Data + (string.Size - size);
	string.Size = size;
	return string;
}

char* Str_ToCStr(String str, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	char* out = ALLOC(arena, char, str.Size+1);
	memcpy(out, str.Data, str.Size);
	out[str.Size] = 0;
	return out;
}

String Str_Concat(String left, String right, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	String out{};
	out.Size = left.Size + right.Size;
	out.Data = ALLOC(arena, u8, out.Size);
	memcpy(out.Data, left.Data, left.Size);
	memcpy(out.Data+left.Size, right.Data, right.Size);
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
			match = match && str->Data[i + f] == from.Data[f];
		}

		if (match)
		{
			for (i32 t = 0; t < to.Size; t++)
			{
				str->Data[i + t] = to.Data[t];
			}
			if (sizeDelta > 0)
			{
				for (i32 d = 0; d < (str->Size - i - from.Size); d++)
				{
					str->Data[i + to.Size + d] = str->Data[i + from.Size + d];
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
		if (str.Data[i] == c)
		{
			return true;
		}
	}
	return false;
}

i32 Str_Compare(String a, String b)
{
	// TODO(yarik): Ensure return values are write
	if (a.Data == nullptr && b.Data == nullptr)
	{
		return 0;
	}
	else if (a.Data == nullptr)
	{
		return -1;
	}
	else if (b.Data == nullptr)
	{
		return 1;
	}

	i32 minSize = Min(a.Size, b.Size);

	for (i32 i = 0; i < minSize; i++)
	{
		i32 diff = a.Data[i] - b.Data[i];

		if (diff != 0)
		{
			return diff;
		}
	}

	if (a.Size < b.Size)
	{
		return -1;
	}

	if (a.Size > b.Size)
	{
		return 1;
	}

	return 0;
}

bool Str_EndsWith(String str, String pattern)
{
	i32 strIndex = str.Size - pattern.Size;
	if (strIndex < 0)
	{
		return false;
	}
	
	for (i32 i = 0; i < pattern.Size; i++)
	{
		if (str.Data[strIndex++] != pattern.Data[i])
		{
			return false;
		}
	}

	return true;
}

bool Str_BeginsWith(String str, String pattern)
{
	if (str.Size < pattern.Size)
	{
		return false;
	}

	str.Size = pattern.Size;
	return Str_Compare(str, pattern) == 0;
}

i32 Str_FindFirst(String str, char c)
{
	for (i32 i = 0; i < str.Size; i++)
	{
		if (str.Data[i] == c)
		{
			return i;
		}
	}

	return -1;
}

i32 Str_FindLast(String str, char c)
{
	for (i32 i = str.Size-1; i >= 0; i--)
	{
		if (str.Data[i] == c)
		{
			return i;
		}
	}

	return -1;
}


String Str_Format(Arena* arena, char* format, va_list args)
{
	va_list args2;
	va_copy(args2, args);
	
	u64 totalSize = 0;
	for (char* current = format; *current != 0;)
	{		
		if (current[0] == '%')
		{
			Assert(current[1] == 'S' && "Currently Str_Format only supports Strings as it's arguments.");
			String string = va_arg(args, String);
			totalSize += string.Size;
			current += 2;
			continue;
		}

		totalSize++;
		current++;
	}

	String result = String{};
	result.Data = ALLOC(arena, u8, totalSize + 1);
	result.Size = totalSize;

	u64 charsWritten = 0;
	for (char* current = format; *current != 0;)
	{
		char* start = current;
		bool foundArgument = false;
		while (*current != 0)
		{
			if (current[0] == '%' && current[1] == 'S')
			{
				foundArgument = true;
				break;
			}

			current++;
		}
		
		u64 partSize = current - start;
		memcpy(result.Data + charsWritten, start, partSize);
		charsWritten += partSize;

		if (foundArgument)
		{
			String string = va_arg(args2, String);
			if (string.Size > 0)
			{
				memcpy(result.Data + charsWritten, string.Data, string.Size);
				charsWritten += string.Size;
			}

			current += 2;
			continue;
		}

		current++;
	}

	result.Data[result.Size] = 0;

	va_end(args2);
	return result;
}

String Str_Format(Arena* arena, char* format, ...)
{
	va_list args;
	va_start(args, &format);
	String result = Str_Format(arena, format, args);
	va_end(args);
	return result;
}


String Str_FormatMemorySize(u64 bytes, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	u64 KiB = bytes >> 10;
	u64 MiB = bytes >> 20;
	u64 GiB = bytes >> 30;

	if (GiB > 0) return Str_Format(arena, "%S.%S GiB", Str_FromU64(GiB), Str_FromU64(MiB -   (GiB << 10)));
	if (MiB > 0) return Str_Format(arena, "%S.%S MiB", Str_FromU64(MiB), Str_FromU64(KiB -   (MiB << 10)));
	if (KiB > 0) return Str_Format(arena, "%S.%S KiB", Str_FromU64(KiB), Str_FromU64(bytes - (KiB << 10)));
	else return Str_Format(arena, "%S B", Str_FromU64(bytes));
}

String Str_FromU64(u64 num, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	u64 count = 0;
	u64 numCopy = num;

	do
	{
		count++;
		numCopy /= 10;
	} while (numCopy > 0);

	Assert(count > 0);

	String out{};
	out.Size = count;
	out.Data = ALLOC(arena, u8, count);

	numCopy = num;
	for (i64 i = count; i > 0; i--)
	{
		char c = (numCopy % 10) + 48;
		out.Data[i-1] = c;
		numCopy /= 10;
	}

	return out;
}

String Str_FromI64(i64 num, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	u64 count = 0;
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

	u64 sign = uni.AsUnsigned >> 63; //NOTE(yarik): 1 - sign, 0 - none
	u64 mask = uni.AsSigned >> 63; //NOTE(yarik): mask = 0000...0000 OR 1111...111

	u64 numAbs = (uni.AsUnsigned ^ mask) + sign; //NOTE(yarik): It allows numAbs to be |-0x8000...0000| without overflow

	// Allocate string
	count += sign;

	String out{};
	out.Size = count;
	out.Data = ALLOC(arena, u8, count);

	// Fill string with characters
	if (sign != 0)
	{
		out.Data[0] = '-';
	}

	for (i64 i = count; i > sign; i--)
	{
		char c = (numAbs % 10) + 48;
		out.Data[i-1] = c;
		numAbs /= 10;
	}

	return out;
}

String Str_FromF32(f32 num, u32 precision, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	// NOTE(yarik): Check for Infinity or NaN
	{
		union
		{
			f32 F;
			u32 U;
		} F32ToU32;

		F32ToU32.F = num;
		u32 sign = F32ToU32.U >> 31;
		u32 exponent = (F32ToU32.U << 1) >> 24;
		u32 fraction = F32ToU32.U & 0x007FFFFF;
		
		bool isInfinityOrNaN = exponent == 255;
		if (isInfinityOrNaN)
		{
			if (fraction > 0)
			{
				return Str_Copy(STR("NaN"), arena);
			}
			else
			{
				return sign == 0
					? Str_Copy(STR("+Inf."), arena)
					: Str_Copy(STR("-Inf."), arena);
			}
		}
	}
	
	i32 integer = (i32)num;
	f32 fraction = num - (f32)integer;

	String out = Str_FromI64(integer, arena);

	if (precision > 0)
	{
		u64 radixFractionSize = 1 + precision;
		u8* radixFractionData = ALLOC(arena, u8, radixFractionSize); // NOTE(yarik): Should be equal to 'out.Data + out.Size'
		
		Assert(radixFractionData == (out.Data + out.Size)
			&& "Allocated radix string is non contiguous with integer string. Probable cause: Resource contention");

		if (fraction < 0.0f)
		{
			fraction = -fraction;
		}

		radixFractionData[0] = '.';
		for (u32 i = 0; i < precision; i++)
		{
			fraction *= 10;
			char c = (((u32)fraction) % 10) + 48;
			radixFractionData[1 + i] = c;
		}

		out.Size += radixFractionSize;
	}

	return out;
}

String Str_FromF64(f64 num, u32 precision, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	// NOTE(yarik): Check for Infinity or NaN
	{
		union
		{
			f64 F;
			u64 U;
		} F64ToU64;

		F64ToU64.F = num;
		u64 sign = F64ToU64.U >> 63;
		u64 exponent = (F64ToU64.U << 1) >> 53;
		u64 fraction = F64ToU64.U & 0x000FFFFFFFFFFFFF;

		bool isInfinityOrNaN = exponent == 0x7FF;
		if (isInfinityOrNaN)
		{
			if (fraction > 0)
			{
				return Str_Copy(STR("NaN"), arena);
			}
			else
			{
				return sign == 0
					? Str_Copy(STR("+Inf."), arena)
					: Str_Copy(STR("-Inf."), arena);
			}
		}
	}
	
	i64 integer = (i64)num;
	f64 fraction = num - (f64)integer;

	String out = Str_FromI64(integer, arena);

	if (precision > 0)
	{
		u64 radixFractionSize = 1 + precision;
		u8* radixFractionData = ALLOC(arena, u8, radixFractionSize); // NOTE(yarik): Should be equal to 'out.Data + out.Size'

		Assert(radixFractionData == (out.Data + out.Size)
			&& "Allocated radix string is non contiguous with integer string. Probable cause: Resource contention");

		if (fraction < 0.0f)
		{
			fraction = -fraction;
		}

		radixFractionData[0] = '.';
		for (u32 i = 0; i < precision; i++)
		{
			fraction *= 10;
			char c = (((u64)fraction) % 10) + 48;
			radixFractionData[1 + i] = c;
		}

		out.Size += radixFractionSize;
	}

	return out;
}

String Str_FromU64InPlace(u64 num, u8* buffer, u64 bufferCapacity)
{
	u64 count = 0;
	u64 numCopy = num;

	do
	{
		count++;
		numCopy /= 10;
	} while (numCopy > 0);

	String out{};
	out.Size = Min(count, bufferCapacity);
	out.Data = buffer;

	numCopy = num;
	if (count > bufferCapacity)
	{
		numCopy /= pow(10, count - bufferCapacity); // TODO(yarik): Replace pow() with something better
	}

	for (i64 i = out.Size; i > 0; i--)
	{
		char c = (numCopy % 10) + 48;
		out.Data[i - 1] = c;
		numCopy /= 10;
	}

	return out;
}

String Str_FromI64InPlace(i64 num, u8* buffer, u64 bufferCapacity)
{
	u64 count = 0;
	i64 numCopy = num;

	do
	{
		count++;
		numCopy /= 10;
	} while (numCopy != 0);

	// Get sign and absolute value from num
	union
	{
		i64 AsSigned;
		u64 AsUnsigned;
	} uni;
	uni.AsSigned = num;

	u64 sign = uni.AsUnsigned >> 63; //NOTE(yarik): 1 - sign, 0 - none
	u64 mask = uni.AsSigned >> 63; //NOTE(yarik): mask = 0000...0000 OR 1111...111

	u64 numAbs = (uni.AsUnsigned ^ mask) + sign; //NOTE(yarik): It allows numAbs to be |-0x8000...0000| without overflow

	// Prepare result string
	count += sign;

	String out{};
	out.Size = Min(count, bufferCapacity);
	out.Data = buffer;

	if (count > bufferCapacity)
	{
		numAbs /= pow(10, count - bufferCapacity); // TODO(yarik): Replace pow() with something better
	}

	// Fill string with characters
	if (sign != 0 && out.Size > 0)
	{
		out.Data[0] = '-';
	}

	for (i64 i = out.Size; i > sign; i--)
	{
		char c = (numAbs % 10) + 48;
		out.Data[i - 1] = c;
		numAbs /= 10;
	}

	return out;
}

String Str_FromF32InPlace(f32 num, u32 precision, u8* buffer, u64 bufferCapacity)
{
	// NOTE(yarik): Check for Infinity or NaN
	{
		union
		{
			f32 F;
			u32 U;
		} F32ToU32;

		F32ToU32.F = num;
		u32 sign = F32ToU32.U >> 31;
		u32 exponent = (F32ToU32.U << 1) >> 24;
		u32 fraction = F32ToU32.U & 0x007FFFFF;

		bool isInfinityOrNaN = exponent == 255;
		if (isInfinityOrNaN)
		{
			if (fraction > 0)
			{
				String string = Str(buffer, Min(3, bufferCapacity));
				memcpy(string.Data, "NaN", string.Size);
				return string;
			}
			else
			{
				String string = Str(buffer, Min(5, bufferCapacity));
				memcpy(string.Data, sign == 0 ? "+Inf." : "-Inf.", string.Size);
				return string;
			}
		}
	}

	i32 integer = (i32)num;
	f32 fraction = num - (f32)integer;

	String out = Str_FromI64InPlace(integer, buffer, bufferCapacity);

	if (out.Size < bufferCapacity && precision > 0)
	{
		out.Data[out.Size++] = '.';

		if (fraction < 0.0f)
		{
			fraction = -fraction;
		}

		u32 afterRadix = Min(precision, bufferCapacity - out.Size);
		for (u32 i = 0; i < afterRadix; i++)
		{
			fraction *= 10;
			char c = (((u32)fraction) % 10) + 48;
			out.Data[out.Size++] = c;
		}
	}

	return out;
}

String Str_FromF64InPlace(f64 num, u32 precision, u8* buffer, u64 bufferCapacity)
{
	// NOTE(yarik): Check for Infinity or NaN
	{
		union
		{
			f64 F;
			u64 U;
		} F64ToU64;

		F64ToU64.F = num;
		u64 sign = F64ToU64.U >> 63;
		u64 exponent = (F64ToU64.U << 1) >> 53;
		u64 fraction = F64ToU64.U & 0x000FFFFFFFFFFFFF;

		bool isInfinityOrNaN = exponent == 0x7FF;
		if (isInfinityOrNaN)
		{
			if (fraction > 0)
			{
				String string = Str(buffer, Min(3, bufferCapacity));
				memcpy(string.Data, "NaN", string.Size);
				return string;
			}
			else
			{
				String string = Str(buffer, Min(5, bufferCapacity));
				memcpy(string.Data, sign == 0 ? "+Inf." : "-Inf.", string.Size);
				return string;
			}
		}
	}

	i64 integer = (i64)num;
	f64 fraction = num - (f64)integer;

	String out = Str_FromI64InPlace(integer, buffer, bufferCapacity);

	if (out.Size < bufferCapacity && precision > 0)
	{
		out.Data[out.Size++] = '.';

		if (fraction < 0.0f)
		{
			fraction = -fraction;
		}

		u32 afterRadix = Min(precision, bufferCapacity - out.Size);
		for (u32 i = 0; i < afterRadix; i++)
		{
			fraction *= 10;
			char c = (((u64)fraction) % 10) + 48;
			out.Data[out.Size++] = c;
		}
	}

	return out;
}


String Str_FromU64ToHex(u64 num, NumberToHexFlags flags, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	// NOTE(yarik): MS - Most Significant, LS - Least Significant, HB - Half-Byte (4 bits)
	i32 count = 0;
	char chars[18] = {}; // ['0', 'x', MSHB, ..., LSHB, ...] OR [MSHB, ..., LSHB, ...]
	memset(chars, '0', 18); // 'Zero'-out chars

	if (HAS_FLAGS(flags, NumberToHexFlags_PrependPrefix))
	{
		count = 2;
		chars[0] = '0';
		chars[1] = HAS_FLAGS(flags, NumberToHexFlags_CapitalPrefix) ? 'X' : 'x';
	}

	if (num == 0)
	{
		if (HAS_FLAGS(flags, NumberToHexFlags_PrependZeroes))
		{
			count += 16;
		}
		else
		{
			count += 1;
		}
	}
	else
	{
		bool foundFirstHexDigit = HAS_FLAGS(flags, NumberToHexFlags_PrependZeroes);
		for (i32 i = 0; i < 16; i++)
		{
			u64 numCopy = num;
			numCopy = numCopy << (i * 4); // Processing from MSHB to LSHB
			numCopy = numCopy >> 60;

			if (foundFirstHexDigit || numCopy > 0)
			{
				foundFirstHexDigit = true;

				char charOffset = '0';
				if (numCopy >= 0xA)
				{
					char hexBaseOffset = HAS_FLAGS(flags, NumberToHexFlags_CapitalHexes) ? 'A' : 'a';
					charOffset = hexBaseOffset - 0xA;
				}
				chars[count++] = charOffset + numCopy;
			}
		}
	}

	String preallocated = Str(chars, count);
	return Str_Copy(preallocated, arena);
}

String Str_FromI64ToHex(i64 num, NumberToHexFlags flags, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	union
	{
		i64 I;
		u64 U;
	} fromIToU;

	fromIToU.I = num;
	String result = Str_FromU64ToHex(fromIToU.U, flags, arena);
	return result;
}

String Str_FromF32ToHex(f32 num, NumberToHexFlags flags, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	union
	{
		f32 F;
		u32 U;
	} fromF32ToU32;

	fromF32ToU32.F = num;
	String result = Str_FromU64ToHex((u64)fromF32ToU32.U, flags, arena);
	return result;
}

String Str_FromF64ToHex(f64 num, NumberToHexFlags flags, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	union
	{
		f64 F;
		u64 U;
	} fromF64ToU64;

	fromF64ToU64.F = num;
	String result = Str_FromU64ToHex(fromF64ToU64.U, flags, arena);
	return result;
}

String Str_FromU64ToHexInPlace(u64 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity)
{
	// NOTE(yarik): MS - Most Significant, LS - Least Significant, HB - Half-Byte (4 bits)
	i32 count = 0;
	char chars[18] = {}; // ['0', 'x', MSHB, ..., LSHB, ...] OR [MSHB, ..., LSHB, ...]
	memset(chars, '0', 18); // 'Zero'-out chars

	if (HAS_FLAGS(flags, NumberToHexFlags_PrependPrefix))
	{
		count = 2;
		chars[0] = '0';
		chars[1] = HAS_FLAGS(flags, NumberToHexFlags_CapitalPrefix) ? 'X' : 'x';
	}

	if (num == 0)
	{
		if (HAS_FLAGS(flags, NumberToHexFlags_PrependZeroes))
		{
			count += 16;
		}
		else
		{
			count += 1;
		}
	}
	else
	{
		bool foundFirstHexDigit = HAS_FLAGS(flags, NumberToHexFlags_PrependZeroes);
		for (i32 i = 0; i < 16; i++)
		{
			u64 numCopy = num;
			numCopy = numCopy << (i * 4); // Processing from MSHB to LSHB
			numCopy = numCopy >> 60;

			if (foundFirstHexDigit || numCopy > 0)
			{
				foundFirstHexDigit = true;

				char charOffset = '0';
				if (numCopy >= 0xA)
				{
					char hexBaseOffset = HAS_FLAGS(flags, NumberToHexFlags_CapitalHexes) ? 'A' : 'a';
					charOffset = hexBaseOffset - 0xA;
				}
				chars[count++] = charOffset + numCopy;
			}
		}
	}

	String string = Str(buffer, Min(count, bufferCapacity));
	memcpy(string.Data, chars, string.Size);
	return string;
}

String Str_FromI64ToHexInPlace(i64 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity)
{
	union
	{
		i64 I;
		u64 U;
	} fromIToU;

	fromIToU.I = num;
	String result = Str_FromU64ToHexInPlace(fromIToU.U, flags, buffer, bufferCapacity);
	return result;
}

String Str_FromF32ToHexInPlace(f32 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity)
{
	union
	{
		f32 F;
		u32 U;
	} fromF32ToU32;

	fromF32ToU32.F = num;
	String result = Str_FromU64ToHexInPlace((u64)fromF32ToU32.U, flags, buffer, bufferCapacity);
	return result;
}

String Str_FromF64ToHexInPlace(f64 num, NumberToHexFlags flags, u8* buffer, u64 bufferCapacity)
{
	union
	{
		f64 F;
		u64 U;
	} fromF64ToU64;

	fromF64ToU64.F = num;
	String result = Str_FromU64ToHexInPlace(fromF64ToU64.U, flags, buffer, bufferCapacity);
	return result;
}


u64 Str_ToU64(String string)
{
	u64 unsignedValue = 0;

	// Skip sign if any
	i32 i = string.Data[0] == '-' || string.Data[0] == '+';
	
	while (i < string.Size)
	{
		u8 character = string.Data[i];
		Assert(character >= '0' && character <= '9');

		u8 digit = character - '0';
		unsignedValue = unsignedValue * 10 + digit;

		i++;
	}

	return unsignedValue;
}

i64 Str_ToI64(String string)
{
	i64 intValue = 0;

	// Skip sign if any
	i32 i = string.Data[0] == '-' || string.Data[0] == '+';

	while (i < string.Size)
	{
		u8 character = string.Data[i];
		Assert(character >= '0' && character <= '9');

		u8 digit = character - '0';
		intValue = intValue * 10 + digit;

		i++;
	}

	return string.Data[0] == '-'
		? -intValue
		: intValue;
}

f64 Str_ToF64(String string)
{
	union
	{
		u64 U;
		f64 F;
	} U64ToF64;

	if (Str_Compare(string, STR("NaN")) == 0)
	{
		U64ToF64.U = 0xFFFFFFFFFFFFFFFF;
		return U64ToF64.F;
	}
	else if (Str_Compare(string, STR("+Inf.")) == 0)
	{
		U64ToF64.U = 0x7FF0000000000000;
		return U64ToF64.F;
	}
	else if (Str_Compare(string, STR("-Inf.")) == 0)
	{
		U64ToF64.U = 0xFFF0000000000000;
		return U64ToF64.F;
	}
	else
	{
		u64 radixPointIndex;
		for (radixPointIndex = 0; radixPointIndex < string.Size; radixPointIndex++)
		{
			if (string.Data[radixPointIndex] == '.')
			{
				break;
			}
		}

		f64 result = (f64)Str_ToI64(Str(string.Data, radixPointIndex));

		if (radixPointIndex < string.Size)
		{
			u64 fractionSize = string.Size - radixPointIndex - 1;
			f64 fraction = (f64)Str_ToU64(Str(string.Data + radixPointIndex + 1, fractionSize));
			
			if (string.Data[0] == '-')
			{
				fraction *= -1.0;
			}

			fraction /= pow(10, fractionSize);
			result += fraction;
		}

		return result;
	}
}

u64 Str_ToU64FromHex(String string)
{
	u64 unsignedValue = 0;

	i32 i = 0;
	if (string.Data[0] == '0'
		&& (string.Data[1] == 'x' || string.Data[1] == 'X'))
	{
		i = 2;
	}

	Assert(string.Size - i <= 16);

	while (i < string.Size)
	{
		u8 character = string.Data[i];
		Assert(character >= '0' && character <= '9'
			|| character >= 'A' && character <= 'F'
			|| character >= 'a' && character <= 'f');

		u8 number;
		if (character >= '0' && character <= '9')
		{
			number = character - 48;
		}
		else if (character >= 'A' && character <= 'F')
		{
			number = character - 55;
		}
		else /* if (character >= 'a' && character <= 'f') */
		{
			number = character - 87;
		}

		unsignedValue = unsignedValue * 16 + number;

		i++;
	}

	return unsignedValue;
}

i64 Str_ToI64FromHex(String string)
{
	union
	{
		u64 U;
		i64 I;
	} fromUToI;

	fromUToI.U = Str_ToU64FromHex(string);
	return fromUToI.I;
}

f32 Str_ToF32FromHex(String string)
{
	union
	{
		u32 U;
		f32 F;
	} fromU32ToF32;

	fromU32ToF32.U = (u32)Str_ToU64FromHex(string);
	return fromU32ToF32.F;
}

f64 Str_ToF64FromHex(String string)
{
	union
	{
		u64 U;
		f64 F;
	} fromU64ToF64;

	fromU64ToF64.U = Str_ToU64FromHex(string);
	return fromU64ToF64.F;
}


StringNode* Str_List_PushNode(StringList* list, StringNode* node)
{
	if (list->First)
	{
		list->Last->Next = node;
		list->Last = node;
		node->Next = nullptr;
	}
	else
	{
		list->First = node;
		list->Last = node;
		node->Next = nullptr;
	}

	list->NodeCount += 1;
	list->TotalSize += node->String.Size;
	return node;
}

StringNode* Str_List_PushNodeFront(StringList* list, StringNode* node)
{
	if (list->First)
	{
		node->Next = list->First;
		list->First = node;
	}
	else
	{
		list->First = node;
		list->Last = node;
		node->Next = nullptr;
	}

	list->NodeCount += 1;
	list->TotalSize += node->String.Size;
	return node;
}

StringNode* Str_List_Push(StringList* list, String string, Arena* arena)
{
	StringNode* node = ALLOC(arena, StringNode, 1);
	node->String = string;
	node->Next = nullptr;

	Str_List_PushNode(list, node);
	return node;
}

StringNode* Str_List_PushFront(StringList* list, String string, Arena* arena)
{
	StringNode* node = ALLOC(arena, StringNode, 1);
	node->String = string;
	node->Next = nullptr;

	Str_List_PushNodeFront(list, node);
	return node;
}

StringNode* Str_List_Pop(StringList* list)
{
	StringNode* node = nullptr;

	if (list->NodeCount > 0)
	{
		node = list->Last;

		list->NodeCount -= 1;
		list->TotalSize -= list->Last->String.Size;

		if (list->First == list->Last)
		{
			list->First = nullptr;
			list->Last = nullptr;
		}
		else
		{
			StringNode* penultimate = list->First;
			while (penultimate->Next != list->Last)
			{
				penultimate = penultimate->Next;
			}

			list->Last = penultimate;
			list->Last->Next = nullptr;
		}
	}

	return node;
}

StringNode* Str_List_PopFront(StringList* list)
{
	StringNode* node = nullptr;

	if (list->NodeCount > 0)
	{
		node = list->First;
		Assert(list->TotalSize >= list->First->String.Size);

		list->NodeCount -= 1;
		list->TotalSize -= list->First->String.Size;
		
		if (list->First == list->Last)
		{
			list->First = nullptr;
			list->Last = nullptr;
		}
		else
		{
			list->First = list->First->Next;
		}
	}

	return node;
}


StringList Str_List_Copy(StringList* list, Arena* arena)
{
	StringList result = StringList{};

	for (StringNode* node = list->First; node != nullptr; node = node->Next)
	{
		StringNode* newNode = ALLOC(arena, StringNode, 1);
		newNode->String = Str_Copy(node->String, arena);
		Str_List_PushNode(&result, newNode);
	}

	return result;
}

void Str_List_ConcatInPlace(StringList* list, StringList* listToPush)
{
	if (listToPush->NodeCount != 0)
	{
		if (list->Last)
		{
			list->NodeCount += listToPush->NodeCount;
			list->TotalSize += listToPush->TotalSize;
			list->Last->Next = listToPush->First;
			list->Last = listToPush->Last;
		}
		else
		{
			*list = *listToPush;
		}

		*listToPush = StringList{};
	}
}


StringList Str_Split(String string, u8* splitChars, u64 splitCharsCount, Arena* arena)
{
	StringList list = StringList{};

	u8* current = string.Data;
	u8* stringEnd = string.Data + string.Size;
	while (current < stringEnd)
	{
		u8* first = current;
		while (current < stringEnd)
		{
			u8 c = *current;
			bool foundSplit = false;
			for (u64 i = 0; i < splitCharsCount; i++)
			{
				if (c == splitChars[i])
				{
					foundSplit = true;
					break;
				}
			}

			if (foundSplit)
			{
				break;
			}

			current++;
		}

		String newString = Str_Range(first, current);

		if (newString.Size > 0)
		{
			StringNode* node = ALLOC(arena, StringNode, 1);
			node->String = newString;
			node->Next = nullptr;

			if (list.First)
			{
				list.Last->Next = node;
				list.Last = node;
			}
			else
			{
				list.First = node;
				list.Last = node;
			}

			list.NodeCount += 1;
			list.TotalSize += node->String.Size;
		}

		current++;
	}

	return list;
}

StringList Str_Split(String string, String splitChars, Arena* arena)
{
	StringList list = Str_Split(string, splitChars.Data, splitChars.Size, arena);
	return list;
}

String Str_List_Join(StringList* list, StringJoin* join, Arena* arena)
{
	u64 separatorCount = list->NodeCount > 0
		? list->NodeCount - 1
		: 0;

	String result = String{};
	result.Size = join->Prefix.Size + join->Postfix.Size + (join->Separator.Size * separatorCount) + list->TotalSize;
	result.Data = ALLOC(arena, u8, result.Size + 1);
	
	// Copy Prefix
	u8* ptr = result.Data;
	memcpy(ptr, join->Prefix.Data, join->Prefix.Size);
	ptr += join->Prefix.Size;

	// Copy Splitted Strings With Separators
	for(StringNode* node = list->First;
		node != nullptr;
		node = node->Next)
	{
		memcpy(ptr, node->String.Data, node->String.Size);
		ptr += node->String.Size;

		if (node->Next != nullptr)
		{
			memcpy(ptr, join->Separator.Data, join->Separator.Size);
			ptr += join->Separator.Size;
		}
	}

	// Copy Postfix
	memcpy(ptr, join->Postfix.Data, join->Postfix.Size);
	ptr += join->Postfix.Size;
	
	// End With Null
	*ptr = 0;

	return result;
}