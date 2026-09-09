#pragma once
#include "CommonCore.h"
#include "Memory.h"
#include "Strings.h"

// Inspired by (and definitely not stolen from) https://github.com/EpicGames/raddebugger/blob/16c447bb79904c8b91342aad433c8f443bbb9b34/src/linker/hash_table.h

union HashMapKey
{
	String String;
	void*  Ptr;
	u64	   U64;
	u32    U32;
};

union HashMapValue
{
	String String;
	void*  Ptr;
	u64	   U64;
	u32    U32;
};

struct HashMapKeyValue
{
	HashMapKey Key;
	HashMapValue Value;
};

union HashMapNode
{
	struct
	{
		HashMapNode* Children[4];
		HashMapKeyValue KeyValue;
		b32 IsLive;
	};
	HashMapNode* Next; // For the free list
};

struct HashMap
{
	Arena* Arena;
	HashMapNode* Root;
	u32 Count;
	u32 TombstoneCount;
	HashMapNode* FreeList;
};

#define HASH_MAP_KEY_MATCH(name) b32 name(HashMapKey* a, HashMapKey* b)
typedef HASH_MAP_KEY_MATCH(HashMapKeyMatchFunc);

HashMap* HashMap_Create(Arena* arena);

String HashMap_Get_Str(HashMap* hashMap, String key);
void*  HashMap_Get_Ptr(HashMap* hashMap, void* key);
u64    HashMap_Get_U64(HashMap* hashMap, u64 key);
u32    HashMap_Get_U32(HashMap* hashMap, u32 key);
u64    HashMap_Get_Str_U64(HashMap* hashMap, String key);

HashMapNode* HashMap_Add_Str_Str(HashMap* hashMap, String key, String value);
HashMapNode* HashMap_Add_U64_U64(HashMap* hashMap, u64 key, u64 value);
HashMapNode* HashMap_Add_U32_U32(HashMap* hashMap, u32 key, u32 value);
HashMapNode* HashMap_Add_Str_U64(HashMap* hashMap, String key, u64 value);

bool HashMap_Remove_Str(HashMap* hashMap, String key);
bool HashMap_Remove_Ptr(HashMap* hashMap, void* key);
bool HashMap_Remove_U64(HashMap* hashMap, u64 key);
bool HashMap_Remove_U32(HashMap* hashMap, u32 key);