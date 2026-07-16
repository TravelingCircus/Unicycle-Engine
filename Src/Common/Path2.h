#include "Common.h"
#pragma once

#define MAX_PATH_SIZE 512

//+---------Convention----------+
//							    |
//	global: d:/some/directory   |
//	global: d:/some/file.ext    |
//							    |
//  local:  some/directory	    |
//  local:  some/file.ext	    |
// 							    |
//+-----------------------------+

enum PathStyle
{
	PathStyle_None,
	PathStyle_Relative,
	PathStyle_UnixAbsolute,
	PathStyle_WindowsAbsolute,

#if PLATFORM_WINDOWS
	PathStyle_SystemAbsolute = PathStyle_WindowsAbsolute,
#elif PLATFORM_LINUX
	PathStyle_SystemAbsolute = PathStyle_UnixAbsolute,
#else
	#error "Unsupported Platform"
#endif
};

#if 0
struct PathTarget
{
	enum Enum
	{
		Invalid = 0,
		Volume = 1,
		Directory = 2,
		File = 3,
	};
};

#define FileExtension_FIELDS(X) \
X(PNG,  1, ".png")			\
X(GLTF, 2, ".gltf")			\
X(GLB,  3, ".glb")			\
X(WAV,  4, ".wav")			\
X(META, 5, ".meta")		    \
X(NTT,  6, ".ntt")		    \
X(BTT,  7, ".btt")		    \
X(MAT,	8, ".mat")			\

struct FileExtension
{
	enum Enum
	{
		Invalid = 0,
#define X(name, value, str) name = value,
		FileExtension_FIELDS(X)
#undef X
	};
};
#endif

PathStyle Path_GetStyle(String string);
StringList Path_Split(String string, Arena* arena);
String Path_List_JoinByStyle(StringList* list, PathStyle style, Arena* arena);
String Path_GetSeparatorFromStyle(PathStyle style);
String Path_ConvertSlashes(String path, PathStyle style, Arena* arena);
String Path_ChopLastSlash(String path);
String Path_SkipLastSlash(String path);
String Path_ChopLastDot(String path);
String Path_SkipLastDot(String path);

String Path_Format(Arena* arena, PathStyle style, char* format, va_list args);
String Path_Format(Arena* arena, PathStyle style, char* format, ...);

#if 1
String Path_AbsoluteToDataLocal(String absolutePath, Arena* arena = nullptr);
FileExtension::Enum Path_GetExtension(String path);
PathTarget::Enum Path_Target(String path);
#endif

bool Path_Exists(String path);

String Path_GetFileName(String path);

bool Path_CreateDirectory(String path);
bool Path_DeleteDirectory(String path);
String* Path_ListFiles(String path, u64* outCount, Arena* arena = nullptr);
String* Path_ListSubdirs(String path, u64* outCount, Arena* arena = nullptr);

u8* File_Read(String path, Allocator allocator, u64* outSize);
u8* File_Read(String path, Arena* arena, u64* outSize);
Buffer File_Read(String path, Arena* arena);
bool File_Write(String path, void* data, u64 size);
bool File_Write(String path, Buffer buffer);
bool File_Delete(String path);
u64 File_GetSize(String path);