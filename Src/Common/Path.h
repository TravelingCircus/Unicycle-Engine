#include "Common.h"
#pragma once

#ifdef PLATFORM_WINDOWS
	#define PATH_SEPARATOR_CHAR '\\'
#else
	#define PATH_SEPARATOR_CHAR '/'
#endif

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

// TODO(nashik): Nuke this Hermen Hulst ass API from the orbit!

struct Path
{
	String Path;
};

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

Path Path_Format(const char* original, Arena* arena = nullptr);
Path Path_Format(String original, Arena* arena = nullptr);
Path Path_Append(Path left, Path right, Arena* arena = nullptr);
bool Path_IsAbsolute(Path path);
bool Path_Exists(Path path);
Path Path_AbsoluteToDataLocal(Path absolutePath, Arena* arena = nullptr);
FileExtension::Enum Path_GetExtension(Path path);
PathTarget::Enum Path_Target(Path path);
String Path_GetFileName(Path path);

struct PathIterator
{
	String Current;
	Path UpToCurrent;
	Path FullPath;
	u32 CharIndex;
};

PathIterator Path_Iterator(Path path);
//returns true when a valid "Current" is yielded (end of path isn't reached)
bool Path_Iterator_Next(PathIterator* iterator);

bool Path_CreateDirectory(Path directory);
bool Path_DeleteDirectory(Path directory);
Path* Path_ListFiles(Path directory, u32* count, Arena* arena = nullptr);
Path* Path_ListSubdirs(Path directory, u32* count, Arena* arena = nullptr);

u8* File_Read(Path file, Allocator allocator, u64* outSize);
u8* File_Read(Path file, Arena* arena, u64* outSize);
Buffer File_Read(Path file, Arena* arena);
bool File_Write(Path file, void* data, u64 size);
bool File_Write(Path file, Buffer buffer);
bool File_Delete(Path file);
u64 File_GetSize(Path file);
u64 File_LastEditTime(Path file);