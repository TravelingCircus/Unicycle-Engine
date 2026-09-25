#include "Path.h"
#include "Platform.h"
#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_filesystem.h>

extern GameMemory g_GameMemory;

PathStyle Path_GetStyle(String string)
{
	PathStyle style = PathStyle_Relative;
	if (string.Size >= 1 && string.Data[0] == '/')
	{
		style = PathStyle_UnixAbsolute;
	}
	else if (string.Size >= 2 && Char_IsAlpha(string.Data[0]) && string.Data[1] == ':')
	{
		if (string.Size == 2 || (string.Data[2] == '/' || string.Data[2] == '\\'))\
		{
			style = PathStyle_WindowsAbsolute;
		}
	}

	return style;
}

StringList Path_Split(String string, Arena* arena)
{
	StringList result = Str_Split(string, (u8*)"/\\", 2, arena);
	return result;
}

String Path_List_JoinByStyle(StringList* list, PathStyle style, Arena* arena)
{
	StringJoin join = StringJoin{};
	switch (style)
	{
		case PathStyle_None: break;
		case PathStyle_Relative:
			join.Separator = STR("/");
			break;
		case PathStyle_UnixAbsolute:
			join.Prefix = STR("/");
			join.Separator = STR("/");
			break;
		case PathStyle_WindowsAbsolute:
			join.Separator = STR("\\");
			break;
	}

	String result = Str_List_Join(list, &join, arena);
	return result;
}

String Path_GetSeparatorFromStyle(PathStyle style)
{
	String result = String{};
	switch (style)
	{
		case PathStyle_None: break;
		case PathStyle_Relative:
			result = STR("/");
			break;
		case PathStyle_UnixAbsolute:
			result = STR("/");
			break;
		case PathStyle_WindowsAbsolute:
			result = STR("\\");
			break;
	}

	return result;
}

String Path_ConvertSlashes(String path, PathStyle style, Arena* arena)
{
	StringList list = Path_Split(path, g_GameMemory.FrameArena);
	StringJoin join = StringJoin{};
	join.Separator = Path_GetSeparatorFromStyle(style);
	String result = Str_List_Join(&list, &join, arena);
	return result;
}

String Path_ChopLastSlash(String path)
{
	if (path.Size > 0)
	{
		u8* current = path.Data + path.Size - 1;
		while (current >= path.Data)
		{
			if (*current == '/' || *current == '\\')
			{
				break;
			}

			current--;
		}

		if (current >= path.Data)
		{
			path.Size = (u64)(current - path.Data);
		}
		else
		{
			path.Size = 0;
		}
	}

	return path;
}

String Path_SkipLastSlash(String path)
{
	if (path.Size > 0)
	{
		u8* current = path.Data + path.Size - 1;
		while (current >= path.Data)
		{
			if (*current == '/' || *current == '\\')
			{
				break;
			}

			current--;
		}

		if (current >= path.Data)
		{
			current++;
			path.Size = (u64)(path.Data + path.Size - current);
			path.Data = current;
		}
	}

	return path;
}

String Path_ChopLastDot(String path)
{
	String result = path;
	u64 amount = path.Size;
	while (amount > 0)
	{
		amount--;
		if (path.Data[amount] == '.')
		{
			result = Str_Prefix(path, amount);
			break;
		}
	}

	return result;
}

String Path_SkipLastDot(String path)
{
	String result = path;
	u64 amount = path.Size;
	while (amount > 0)
	{
		amount--;
		if (path.Data[amount] == '.')
		{
			result = Str_Skip(path, amount + 1);
			break;
		}
	}

	return result;
}


String Path_Format(Arena* arena, PathStyle style, char* format, va_list args)
{
	String result = Str_Format(g_GameMemory.FrameArena, format, args);
	result = Path_ConvertSlashes(result, style, arena);
	return result;
}

String Path_Format(Arena* arena, PathStyle style, char* format, ...)
{
	va_list args;
	va_start(args, &format);
	String result = Path_Format(arena, style, format, args);
	va_end(args);
	return result;
}


bool Path_Exists(String path)
{
	if (path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}

	char pathTemp[MAX_PATH_SIZE + 1];
	memcpy(pathTemp, path.Data, path.Size);
	pathTemp[path.Size] = 0;

	return SDL_GetPathInfo(pathTemp, nullptr);
}

String Path_AbsoluteToDataRelative(String absolutePath, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	StringList pathParts = Path_Split(absolutePath, g_GameMemory.FrameArena);
	while (Str_Compare(pathParts.First->String, STR("Data")) != 0)
	{
		Str_List_PopFront(&pathParts);

		Assert(pathParts.First != nullptr && "Invalid absolute path. It doesn't contain 'Data' folder");
	}

	String result = Path_List_JoinByStyle(&pathParts, PathStyle_Relative, arena);
	return result;
}

String Path_ConvertToDataRelative(String path, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	PathStyle pathStyle = Path_GetStyle(path);
	String relativePath = pathStyle == PathStyle_Relative
		? Str_Copy(path, arena)
		: Path_AbsoluteToDataRelative(path, arena);
	return relativePath;
}

String Path_DataRelativeToDataStyle(String dataRelativePath, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	Assert(Str_BeginsWith(dataRelativePath, STR("Data")));

	Config* config = &g_GameMemory.Config;
	PathStyle dataPathStyle = Path_GetStyle(config->DataPath);

	String result = dataPathStyle == PathStyle_Relative
		? Str_Copy(dataRelativePath, arena)
		: Path_Format(arena, dataPathStyle, "%S/%S", Path_ChopLastSlash(config->DataPath), dataRelativePath);

	return result;
}

FileExtension Path_GetExtension(String path)
{
	String extension = Path_SkipLastDot(path);

	u64 strHash = Hash(extension);

#define X(name, value, str) constexpr u64 name = Hash(str);
	FileExtension_FIELDS(X)
#undef X

	switch (strHash)
	{
#define X(name, value, str) case name: return value;
		FileExtension_FIELDS(X)
#undef X
	}

	return FileExtension_Invalid;
}

PathTarget Path_Target(String path)
{
	if (path.Size == 2 && Char_IsAlpha(path.Data[0]) && path.Data[1] == ':')
	{
		return PathTarget_Volume;
	}
	else if (Str_ContainsChar(path, '.'))	//NOTE this logic is completely broken
	{										//TODO replace this with an actual OS call
		return PathTarget_File;
	}
	else
	{
		return PathTarget_Directory;
	}
}

String Path_GetFileName(String filePath)
{
	String fileName = String{};
	if (filePath.Size > 0)
	{
		fileName = Path_ChopLastDot(filePath);
		fileName = Path_SkipLastSlash(fileName);
	}

	return fileName;
}

bool Path_CreateDirectory(String path)
{
	const char* pathC = Str_ToCStr(path);
	return SDL_CreateDirectory(pathC);
}

bool Path_DeleteDirectory(String path)
{
	if (!Path_Exists(path))
	{
		return true;
	}
	
	const char* pathC = Str_ToCStr(path);

	SDL_PathInfo info;
	if (!SDL_GetPathInfo(pathC, &info))
	{
		return false;
	}

	if (info.type == SDL_PATHTYPE_FILE)
	{
		return SDL_RemovePath(pathC);
	}

	i32 entriesCount = 0;
	char** entries = SDL_GlobDirectory(pathC, 0, 0, &entriesCount);

	PathStyle style = Path_GetStyle(path);
	StringList pathList = Path_Split(path, g_GameMemory.FrameArena);
	
	for (i32 i = 0; i < entriesCount; i++)
	{
		StringList fileList = pathList;
		
		String fileName = Str_FromCStr(entries[i]);
		Str_List_Push(&fileList, fileName, g_GameMemory.FrameArena);

		String filePath = Path_List_JoinByStyle(&fileList, style, g_GameMemory.FrameArena);
		char* filePathC = Str_ToCStr(filePath);

		SDL_PathInfo info;
		if (!SDL_GetPathInfo(filePathC, &info))
		{
			return false;
		}

		if (info.type == SDL_PATHTYPE_DIRECTORY)
		{
			Path_DeleteDirectory(filePath);
		}
		else
		{
			SDL_RemovePath(filePathC);
		}
	}

	return SDL_RemovePath(pathC);
}

String* Path_ListFiles(String path, u64* outCount, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	*outCount = 0;
	char** entries = SDL_GlobDirectory(Str_ToCStr(path), 0, 0, (i32*)outCount);

	if (entries == nullptr || *outCount == 0)
	{
		return nullptr;
	}

	String* outFiles = ALLOC(arena, String, *outCount);

	for (i32 i = 0; i < *outCount; i++)
	{
		String file = Str_FromCStr(entries[i]);
		if (!Str_ContainsChar(file, '.'))
		{
			continue;
		}

		outFiles[i] = Str_Copy(file, arena);
	}

	SDL_free(entries);
	return outFiles;
}

String* Path_ListSubdirs(String path, u64* outCount, Arena* arena)
{
	if (arena == nullptr)
	{
		arena = g_GameMemory.FrameArena;
	}

	*outCount = 0;
	char** entries = SDL_GlobDirectory(Str_ToCStr(path), "*", 0, (i32*)outCount);

	if (!entries || *outCount == 0)
	{
		return nullptr;
	}

	String* outDirs = ALLOC(arena, String, *outCount);

	PathStyle style = Path_GetStyle(path);
	StringList pathList = Path_Split(path, g_GameMemory.FrameArena);

	for (i32 i = 0; i < *outCount; i++)
	{
		StringList fileList = pathList;

		String entryName = Str_FromCStr(entries[i]);
		Str_List_Push(&fileList, entryName, g_GameMemory.FrameArena);

		String entryPath = Path_List_JoinByStyle(&fileList, style, g_GameMemory.FrameArena);
		char* entryPathC = Str_ToCStr(entryPath);

		SDL_PathInfo info;
		if (!SDL_GetPathInfo(entryPathC, &info))
		{
			continue;
		}

		if (info.type != SDL_PATHTYPE_DIRECTORY)
		{
			continue;
		}

		outDirs[i] = Str_Copy(entryName, arena);
	}

	SDL_free(entries);
	return outDirs;
}

u64 File_GetSize(String filePath)
{
	Assert(Path_Exists(filePath) && "Given path does not exist!");
	Assert(Path_Target(filePath) == PathTarget_File && "Given path is not a file!");

		if (filePath.Size > MAX_PATH_SIZE)
		{
			Assert(false && "Shouldn't hit this");
			return false;
		}
	char pathCStr[MAX_PATH_SIZE + 1];

	memcpy(pathCStr, filePath.Data, filePath.Size);
	pathCStr[filePath.Size] = 0;

	SDL_IOStream* stream = SDL_IOFromFile(pathCStr, "r");

	u64 fileSize = SDL_GetIOSize(stream);
	SDL_CloseIO(stream);
	Assert(fileSize != 0 && "Failed to read file size!");
	return fileSize;
}

u8* File_Read(String filePath, Allocator allocator, u64* outSize)
{
	Assert(Path_Exists(filePath) && "Given path does not exist!");
	Assert(Path_Target(filePath) == PathTarget_File && "Given path is not a file!");

	if (filePath.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}
	char pathCStr[MAX_PATH_SIZE + 1];

	memcpy(pathCStr, filePath.Data, filePath.Size);
	pathCStr[filePath.Size] = 0;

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

u8* File_Read(String filePath, Arena* arena, u64* outSize)
{
	Allocator allocator = Wrap(AllocatorType_Arena, arena);
	return File_Read(filePath, allocator, outSize);
}

Buffer File_Read(String filePath, Arena* arena)
{
	Buffer buffer = Buffer{};
	buffer.Data = File_Read(filePath, arena, &buffer.Size);
	return buffer;
}

bool File_Write(String path, void* data, u64 size)
{
	if (path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}

	// Handle Directories
	{
		String lastDirectoryPath = Path_ChopLastSlash(path);

		char dirTemp[MAX_PATH_SIZE + 1];
		memcpy(dirTemp, lastDirectoryPath.Data, lastDirectoryPath.Size);
		dirTemp[lastDirectoryPath.Size] = 0;

		SDL_CreateDirectory(dirTemp);
	}

	char pathTemp[MAX_PATH_SIZE + 1];
	memcpy(pathTemp, path.Data, path.Size);
	pathTemp[path.Size] = 0;

	SDL_IOStream* stream = SDL_IOFromFile(pathTemp, "w+");
	u64 bytesWritten = SDL_WriteIO(stream, data, size);
	SDL_FlushIO(stream);
	SDL_CloseIO(stream);

	return bytesWritten == size;
}

bool File_Write(String path, Buffer buffer)
{
	return File_Write(path, buffer.Data, buffer.Size);
}

bool File_Write(String path, StringList* list)
{
	if (path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}

	// Handle Directories
	{
		String lastDirectoryPath = Path_ChopLastSlash(path);

		char dirTemp[MAX_PATH_SIZE + 1];
		memcpy(dirTemp, lastDirectoryPath.Data, lastDirectoryPath.Size);
		dirTemp[lastDirectoryPath.Size] = 0;

		SDL_CreateDirectory(dirTemp);
	}

	char pathTemp[MAX_PATH_SIZE + 1];
	memcpy(pathTemp, path.Data, path.Size);
	pathTemp[path.Size] = 0;

	u64 bytesWritten = 0;
	SDL_IOStream* stream = SDL_IOFromFile(pathTemp, "w+");

	StringNode* node = list->First;
	while (node != nullptr)
	{
		String string = node->String;
		if (string.Size > 0)
		{
			bytesWritten += SDL_WriteIO(stream, string.Data, string.Size);
		}

		node = node->Next;
	}

	SDL_FlushIO(stream);
	SDL_CloseIO(stream);

	return bytesWritten == list->TotalSize;
}

bool File_Delete(String path)
{
	if (path.Size > MAX_PATH_SIZE)
	{
		Assert(false && "Shouldn't hit this");
		return false;
	}
	char pathTemp[MAX_PATH_SIZE + 1];

	memcpy(pathTemp, path.Data, path.Size);
	pathTemp[path.Size] = 0;

	return SDL_RemovePath(pathTemp);
}