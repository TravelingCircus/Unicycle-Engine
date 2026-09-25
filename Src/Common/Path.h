#pragma once
#include "CommonCore.h"
#include "Memory.h"
#include "Strings.h"

#define MAX_PATH_SIZE 512

//+------------Convention------------+
//|									 |
//|	Relative: some/directory		 |
//|	Relative: some/file.ext			 |
//|									 |
//|	Absolute(Win): d:\some\directory |
//|	Absolute(Win): d:\some\file.ext  |
//|									 |
//|	Absolute(Unix): /some/directory	 |
//|	Absolute(Unix): /some/file.ext	 |
//| 								 |
//+----------------------------------+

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

typedef u32 PathTarget;
enum PathTarget_
{
	PathTarget_Invalid = 0,
	PathTarget_Volume = 1,
	PathTarget_Directory = 2,
	PathTarget_File = 3
};

#define FileExtension_FIELDS(X) \
X(PNG,  1, "png")			\
X(GLTF, 2, "gltf")			\
X(GLB,  3, "glb")			\
X(WAV,  4, "wav")			\
X(META, 5, "meta")		    \
X(NTT,  6, "ntt")		    \
X(BTT,  7, "btt")		    \
X(MAT,	8, "mat")			\
X(PREF,	9, "pref")			

typedef u32 FileExtension;
enum FileExtension_
{
	FileExtension_Invalid = 0,
#define X(name, value, str) FileExtension_##name = value,
	FileExtension_FIELDS(X)
#undef X
	FileExtension_COUNT
};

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

String Path_AbsoluteToDataRelative(String absolutePath, Arena* arena = nullptr);
String Path_ConvertToDataRelative(String path, Arena* arena = nullptr);
String Path_DataRelativeToDataStyle(String dataRelativePath, Arena* arena = nullptr);
FileExtension Path_GetExtension(String path);
PathTarget Path_Target(String path);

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
bool File_Write(String path, StringList* list);
bool File_Delete(String path);
u64 File_GetSize(String path);