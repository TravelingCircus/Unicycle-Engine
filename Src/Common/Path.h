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
//  local:  /some/directory	    |
//  local:  /some/file.ext	    |
// 							    |
//+-----------------------------+

// TODO(nashik): Nuke this Hermen Hulst ass API from the orbit!

namespace UniIO
{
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

	Path Path_Format(const char* original, Memory::Arena* arena = nullptr);
	Path Path_Format(String original, Memory::Arena* arena = nullptr);
	Path Path_Append(Path left, Path right, Memory::Arena* arena = nullptr);
	bool Path_IsGlobal(Path path);
	bool Path_Exists(Path path);
	Path Path_GlobalToResourceLocal(Path globalPath, Memory::Arena* arena = nullptr);
	FileExtension::Enum Path_GetExtension(Path path);
	PathTarget::Enum Path_Target(Path path);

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

	bool CreateDirectory(Path directory, Memory::Arena* arena = nullptr);
	Path* ListFiles(Path directory, u32* count, Memory::Arena* arena = nullptr);

	u8* File_Read(Path file, Memory::Allocator allocator, u64* outSize);
	bool File_Write(Path file, void* data, u64 size);
	bool File_Delete(Path file);
	u64 File_GetSize(Path file);
	u64 File_LastEditTime(Path file);
}