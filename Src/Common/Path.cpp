#include "Common.h"
#include "Path.h"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_filesystem.h>

#include "Platform.h"

extern GameMemory g_GameMemory;

Path Path_Format(const char* original, Arena* arena)
{
	return Path_Format(Str_FromCStr(original), arena);
}

Path Path_Format(String original, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	String formated = Str_Copy(original, arena);
	if (PATH_SEPARATOR_CHAR == '/')
	{
		Str_ReplaceInplace(&formated, STR("\\"), STR("/"));
	}
	else
	{
		Str_ReplaceInplace(&formated, STR("/"), STR("\\"));
	}

	if (formated.Data[formated.Size - 1] == PATH_SEPARATOR_CHAR)
	{
		formated.Data[formated.Size - 1] = 0;
		formated.Size -= 1;
	}

	Path out{};
	out.Path = formated;
	return out;
}

Path Path_Append(Path left, Path right, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	Path out{};

	bool leftSeparator = left.Path.Data[left.Path.Size - 1] == PATH_SEPARATOR_CHAR;
	bool rightSeparator = right.Path.Data[0] == PATH_SEPARATOR_CHAR;

	i32 outSize = left.Path.Size + right.Path.Size + 1 - leftSeparator - rightSeparator;
	u8* chars = ALLOC(arena, u8, outSize);

	memcpy(chars, left.Path.Data, left.Path.Size - leftSeparator);
	chars[left.Path.Size - leftSeparator] = PATH_SEPARATOR_CHAR;
	memcpy(chars+left.Path.Size-leftSeparator+1, right.Path.Data + rightSeparator, right.Path.Size - rightSeparator);

	out.Path.Data = chars;
	out.Path.Size = outSize;

	return out;
}

bool Path_IsAbsolute(Path path)
{
	if (path.Path.Size >= 1 && path.Path.Data[0] == '/')
	{
		return true; // Unix Absolute
	}
	else if (path.Path.Size >= 2
		&& Char_IsAlpha(path.Path.Data[0])
		&& path.Path.Data[1] == ':')
	{
		return true; // Windows Absolute
	}
	else
	{
		return false;
	}
}

bool Path_Exists(Path path)
{
	if (path.Path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}
	char temp[MAX_PATH_SIZE + 1];

	memcpy(temp, path.Path.Data, path.Path.Size);
	temp[path.Path.Size] = '\0';

	return SDL_GetPathInfo(temp, nullptr);
}

Path Path_AbsoluteToDataLocal(Path absolutePath, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	PathIterator iterator = Path_Iterator(absolutePath);
	while (Path_Iterator_Next(&iterator))
	{
		bool isDataDirectory =
			Path_Target(iterator.UpToCurrent) == PathTarget::Directory
			&& Str_Compare(iterator.Current, STR("Data")) == 0;
		if (!isDataDirectory)
		{
			continue;
		}

		String pathAfterCurrent = Str(iterator.FullPath.Path.Data + iterator.UpToCurrent.Path.Size, iterator.FullPath.Path.Size - iterator.UpToCurrent.Path.Size);

		Path out{};
		out.Path = Str_Concat(STR("Data\\"), pathAfterCurrent, arena);
		return out;
	}

	Assert(false && "Input path wasn't a resource path");
	return Path{};
}

FileExtension::Enum Path_GetExtension(Path path)
{
	i32 dotIndex = Str_FindLast(path.Path, '.');
	if (dotIndex == -1 || dotIndex >= path.Path.Size-1) return FileExtension::Invalid;

	u64 strHash = Hash(path.Path.Data + dotIndex, path.Path.Size - dotIndex);

#define X(name, value, str) constexpr u64 name = Hash(str);
	FileExtension_FIELDS(X)
#undef X

	switch (strHash)
	{
#define X(name, value, str) case name: return (FileExtension::Enum)value;
		FileExtension_FIELDS(X)
#undef X
	}

	return FileExtension::Invalid;
}

PathTarget::Enum Path_Target(Path path)
{
	if (path.Path.Size == 2 && path.Path.Data[1] == ':')
	{
		return PathTarget::Volume;
	}
	else if (Str_ContainsChar(path.Path, '.'))  //NOTE this logic is completely broken
	{											//TODO replace this with an actual OS call
		return PathTarget::File;
	}
	else
	{
		return PathTarget::Directory;
	}
}

String Path_GetFileName(Path path)
{
	if (path.Path.Size > 0 && path.Path.Data != nullptr)
	{
		i32 separatorIndex = Str_FindLast(path.Path, PATH_SEPARATOR_CHAR);
		i32 dotIndex = Str_FindLast(path.Path, '.');

		String fileName = Str(&path.Path.Data[separatorIndex+1], path.Path.Size - (separatorIndex + 1) - (path.Path.Size - dotIndex));
		return fileName;
	}
	else
	{
		return String{};
	}
}

PathIterator Path_Iterator(Path path)
{
	PathIterator out{};
	out.FullPath = path;
	out.CharIndex = -1;
	return out;
}

bool Path_Iterator_Next(PathIterator* iterator)
{
	String fullPath = iterator->FullPath.Path;
	bool reachedEnd = iterator->UpToCurrent.Path.Size >= fullPath.Size;
	if (reachedEnd) return false;

	u32 startIndex = iterator->CharIndex == -1
		? 0
		: iterator->UpToCurrent.Path.Size;
	u32 endIndex = fullPath.Size;
	for (i32 i = startIndex; i < fullPath.Size; i++)
	{
		if (fullPath.Data[i] == PATH_SEPARATOR_CHAR)
		{
			endIndex = i;
			break;
		}
	}

	iterator->Current.Data = iterator->CharIndex == -1
		? fullPath.Data
		: fullPath.Data + startIndex;
	iterator->Current.Size = endIndex - startIndex;

	iterator->UpToCurrent.Path.Data = fullPath.Data;
	iterator->UpToCurrent.Path.Size = endIndex+1;

	iterator->CharIndex++;

	return true;
}

bool Path_CreateDirectory(Path directory)
{
	const char* path = Str_ToCStr(directory.Path);
	return SDL_CreateDirectory(path);
}

bool Path_DeleteDirectory(Path directory)
{
	if (!Path_Exists(directory)) return true;
	
	const char* path = Str_ToCStr(directory.Path);

	SDL_PathInfo info;
	if (!SDL_GetPathInfo(path, &info)) return false;

	if (info.type == SDL_PATHTYPE_FILE)
	{
		return SDL_RemovePath(path);
	}

	i32 fileCount = 0;
	char** files = SDL_GlobDirectory(Str_ToCStr(directory.Path), 0, 0, &fileCount);
	
	for (i32 i = 0; i < fileCount; i++)
	{
		const char* name = files[i];

		char full[1024];
		SDL_snprintf(full, sizeof(full), "%s/%s", Str_ToCStr(directory.Path), name);

		SDL_PathInfo info;
		if (!SDL_GetPathInfo(full, &info)) return false;

		if (info.type == SDL_PATHTYPE_DIRECTORY)
		{
			Path_DeleteDirectory(Path_Format(full));
		}
		else
		{
			SDL_RemovePath(full);
		}
	}

	return SDL_RemovePath(path);
}

Path* Path_ListFiles(Path directory, u32* count, Arena* arena)
{
	if (arena == nullptr) arena = g_GameMemory.FrameArena;

	i32 fileCount = 0;
	char** files = SDL_GlobDirectory(Str_ToCStr(directory.Path), 0, 0, &fileCount);

	if (files == nullptr || fileCount == 0) return 0;

	Path* out = ALLOC(arena, Path, fileCount);

	for (i32 i = 0; i < fileCount; i++)
	{
		String file = Str_FromCStr(files[i]);
		if (!Str_ContainsChar(file, '.')) continue;

		out[*count].Path = Str_Copy(file, arena);
		(*count)++;
	}

	SDL_free(files);
	return out;
}

Path* Path_ListSubdirs(Path directory, u32* count, Arena* arena)
{
	if (arena == nullptr) arena = g_GameMemory.FrameArena;

	*count = 0;

	i32 n = 0;
	char** entries = SDL_GlobDirectory(Str_ToCStr(directory.Path), "*", 0, &n);
	if (!entries || n == 0) return nullptr;

	Path* out = ALLOC(arena, Path, n);

	for (i32 i = 0; i < n; i++)
	{
		const char* name = entries[i];

		char full[1024];
		SDL_snprintf(full, sizeof(full), "%s/%s", Str_ToCStr(directory.Path), name);

		SDL_PathInfo info;
		if (!SDL_GetPathInfo(full, &info)) continue;

		if (info.type != SDL_PATHTYPE_DIRECTORY) continue;

		out[*count].Path = Str_Copy(Str_FromCStr(name), arena);
		(*count)++;
	}

	SDL_free(entries);
	return out;
}

u64 File_GetSize(Path file)
{
	Assert(Path_Exists(file) && "Given path does not exist!");
	Assert(Path_Target(file) == PathTarget::File && "Given path is not a file!")

		if (file.Path.Size > MAX_PATH_SIZE)
		{
			Assert(false && "Shouldn't hit this");
			return false;
		}
	char pathCStr[MAX_PATH_SIZE + 1];

	memcpy(pathCStr, file.Path.Data, file.Path.Size);
	pathCStr[file.Path.Size] = '\0';

	SDL_IOStream* stream = SDL_IOFromFile(pathCStr, "r");

	u64 fileSize = SDL_GetIOSize(stream);
	SDL_CloseIO(stream);
	Assert(fileSize != 0 && "Failed to read file size!");
	return fileSize;
}

u64 File_LastEditTime(Path file)
{
	// TODO(nashik): implement
	return 0;
}

u8* File_Read(Path file, Allocator allocator, u64* outSize)
{
	Assert(Path_Exists(file) && "Given path does not exist!");
	Assert(Path_Target(file) == PathTarget::File && "Given path is not a file!")

	if (file.Path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}
	char pathCStr[MAX_PATH_SIZE + 1];

	memcpy(pathCStr, file.Path.Data, file.Path.Size);
	pathCStr[file.Path.Size] = '\0';

	SDL_IOStream* stream = SDL_IOFromFile(pathCStr, "r");

	u64 fileSize = SDL_GetIOSize(stream);
	if (fileSize == 0)
	{
		Assert(false && "Failed get file size!");
		return nullptr;
	}

	u8* buffer = Alloc(allocator, fileSize);
	*outSize = SDL_ReadIO(stream, buffer, fileSize);
	SDL_CloseIO(stream);
	Assert(*outSize == fileSize && "Failed to read the whole file");

	return buffer;
}

u8* File_Read(Path file, Arena* arena, u64* outSize)
{
	Allocator allocator = Wrap(AllocatorType::Arena, arena);
	return File_Read(file, allocator, outSize);
}

Buffer File_Read(Path file, Arena* arena)
{
	Buffer buffer = Buffer{};
	buffer.Data = File_Read(file, arena, &buffer.Size);
	return buffer;
}

bool File_Write(Path file, void* data, u64 size)
{
	if (file.Path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}
	char pathTemp[MAX_PATH_SIZE + 1];

	memcpy(pathTemp, file.Path.Data, file.Path.Size);
	pathTemp[file.Path.Size] = '\0';

	PathIterator iterator = Path_Iterator(file);
	while (Path_Iterator_Next(&iterator))
	{
		if (Path_Target(iterator.UpToCurrent) != PathTarget::Directory) continue;

		if (iterator.UpToCurrent.Path.Size > MAX_PATH_SIZE)
		{
			Assert(false && "Shouldn't hit this");
			return false;
		}
		char dirTemp[MAX_PATH_SIZE + 1];

		memcpy(dirTemp, iterator.UpToCurrent.Path.Data, iterator.UpToCurrent.Path.Size);
		dirTemp[iterator.UpToCurrent.Path.Size] = '\0';

		SDL_CreateDirectory(dirTemp);
	}

	SDL_IOStream* stream = SDL_IOFromFile(pathTemp, "w+");
	u64 bytesWritten = SDL_WriteIO(stream, data, size);
	SDL_FlushIO(stream);
	SDL_CloseIO(stream);

	return bytesWritten == size;
}

bool File_Write(Path file, Buffer buffer)
{
	return File_Write(file, buffer.Data, buffer.Size);
}

bool File_Delete(Path file)
{
	if (file.Path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}
	char pathTemp[MAX_PATH_SIZE + 1];

	memcpy(pathTemp, file.Path.Data, file.Path.Size);
	pathTemp[file.Path.Size] = '\0';

	return SDL_RemovePath(pathTemp);
}