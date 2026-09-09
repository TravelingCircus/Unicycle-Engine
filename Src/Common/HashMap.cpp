#include "HashMap.h"

HASH_MAP_KEY_MATCH(HashMap_MatchU32) { return a->U32 == b->U32; }
HASH_MAP_KEY_MATCH(HashMap_MatchU64) { return a->U64 == b->U64; }
HASH_MAP_KEY_MATCH(HashMap_MatchPtr) { return a->Ptr == b->Ptr; }
HASH_MAP_KEY_MATCH(HashMap_MatchStr) { return Str_Compare(a->String, b->String) == 0; }

static HashMapNode** HashMap_Find(HashMap* hashMap, HashMapKey key, u64 hash, HashMapKeyMatchFunc* matchFunc, b32* outFound)
{
	HashMapNode** node = &hashMap->Root;
	HashMapNode** tombstone = nullptr;

	*outFound = false;

	while (*node != nullptr)
	{
		if ((*node)->IsLive)
		{
			if (matchFunc(&key, &(*node)->KeyValue.Key))
			{
				*outFound = true;
				return node;
			}
		}
		else
		{
			tombstone = node;
		}

		node = &(*node)->Children[hash >> 62];

		hash <<= 2;
	}

	if (tombstone != nullptr)
	{
		hashMap->TombstoneCount--;
		return tombstone;
	}

	return node;
}

HashMap* HashMap_Create(Arena* arena)
{
	HashMap* hashMap = ALLOC(arena, HashMap, 1);
	*hashMap = HashMap{};
	hashMap->Arena = arena;
	return hashMap;
}

String HashMap_Get_Str(HashMap* hashMap, String key)
{
	b32 found = false;
	HashMapNode** nodePtr = HashMap_Find(hashMap, { key }, Hash(key), HashMap_MatchStr, &found);
	return found ? (*nodePtr)->KeyValue.Value.String : STR("MISSING");
}

void* HashMap_Get_Ptr(HashMap* hashMap, void* key)
{
	b32 found = false;
	HashMapKey k{};
	k.Ptr = key;
	HashMapNode** nodePtr = HashMap_Find(hashMap, k, Hash((u8*)&key, sizeof(key)), HashMap_MatchPtr, &found);
	return found ? (*nodePtr)->KeyValue.Value.Ptr : nullptr;
}

u64 HashMap_Get_U64(HashMap* hashMap, u64 key)
{
	b32 found = false;
	HashMapNode** nodePtr = HashMap_Find(hashMap, { key }, Hash((u8*)&key, sizeof(key)), HashMap_MatchU64, &found);
	return found ? (*nodePtr)->KeyValue.Value.U64 : 0;
}

u32 HashMap_Get_U32(HashMap* hashMap, u32 key)
{
	b32 found = false;
	HashMapNode** nodePtr = HashMap_Find(hashMap, { key }, Hash((u8*)&key, sizeof(key)), HashMap_MatchU32, &found);
	return found ? (*nodePtr)->KeyValue.Value.U32 : 0;
}

u64 HashMap_Get_Str_U64(HashMap* hashMap, String key)
{
	b32 found = false;
	HashMapNode** nodePtr = HashMap_Find(hashMap, { key }, Hash(key), HashMap_MatchStr, &found);
	return found ? (*nodePtr)->KeyValue.Value.U64 : 0;
}

static HashMapNode* HashMap_Add(HashMap* hashMap, HashMapKeyValue keyValue, u64 hash, HashMapKeyMatchFunc* matchFunc)
{
	b32 found = false;
	HashMapNode** nodePtr = HashMap_Find(hashMap, keyValue.Key, hash, matchFunc, &found);
	if (found) return *nodePtr;

	if (*nodePtr == nullptr)
	{
		if (hashMap->FreeList != nullptr)
		{
			*nodePtr = hashMap->FreeList;
			hashMap->FreeList = hashMap->FreeList->Next;
			(*nodePtr)->Next = nullptr;
		}
		else
		{
			*nodePtr = ALLOC(hashMap->Arena, HashMapNode, 1);
			**nodePtr = HashMapNode{};
		}
	}

	(*nodePtr)->IsLive = true;
	(*nodePtr)->KeyValue = keyValue;

	hashMap->Count++;

	return *nodePtr;
}

HashMapNode* HashMap_Add_Str_Str(HashMap* hashMap, String key, String value)
{
	HashMapKeyValue keyValue{};
	keyValue.Key.String   = Str_Copy(key,   hashMap->Arena);
	keyValue.Value.String = Str_Copy(value, hashMap->Arena);

	return HashMap_Add(hashMap, keyValue, Hash(key), HashMap_MatchStr);
}

HashMapNode* HashMap_Add_U64_U64(HashMap* hashMap, u64 key, u64 value)
{
	HashMapKeyValue keyValue{};
	keyValue.Key.U64   = key;
	keyValue.Value.U64 = value;

	return HashMap_Add(hashMap, keyValue, Hash((u8*)&key, sizeof(key)), HashMap_MatchU64);
}

HashMapNode* HashMap_Add_U32_U32(HashMap* hashMap, u32 key, u32 value)
{
	HashMapKeyValue keyValue{};
	keyValue.Key.U32 = key;
	keyValue.Value.U32 = value;

	return HashMap_Add(hashMap, keyValue, Hash((u8*)&key, sizeof(key)), HashMap_MatchU32);
}

HashMapNode* HashMap_Add_Str_U64(HashMap* hashMap, String key, u64 value)
{
	HashMapKeyValue keyValue{};
	keyValue.Key.String = Str_Copy(key, hashMap->Arena);
	keyValue.Value.U64 = value;

	return HashMap_Add(hashMap, keyValue, Hash(key), HashMap_MatchStr);
}

static bool HashMap_Remove(HashMap* hashMap, HashMapKey key, u64 hash, HashMapKeyMatchFunc* matchFunc)
{
	b32 found = false;
	HashMapNode** nodePtr = HashMap_Find(hashMap, key, hash, matchFunc, &found);

	if (!found) return false;

	(*nodePtr)->IsLive = false;
	(*nodePtr)->KeyValue = HashMapKeyValue{};

	hashMap->Count--;
	hashMap->TombstoneCount++;

	return true;
}

bool HashMap_Remove_Str(HashMap* hashMap, String key)
{
	return HashMap_Remove(hashMap, { key }, Hash(key), HashMap_MatchStr);
}

bool HashMap_Remove_Ptr(HashMap* hashMap, void* key)
{
	HashMapKey k{};
	k.Ptr = key;
	return HashMap_Remove(hashMap, k, Hash((u8*)&key, sizeof(key)), HashMap_MatchPtr);
}

bool HashMap_Remove_U64(HashMap* hashMap, u64 key)
{
	return HashMap_Remove(hashMap, { key }, Hash((u8*)&key, sizeof(key)), HashMap_MatchU64);
}

bool HashMap_Remove_U32(HashMap* hashMap, u32 key)
{
	return HashMap_Remove(hashMap, { key }, Hash((u8*)&key, sizeof(key)), HashMap_MatchU32);
}