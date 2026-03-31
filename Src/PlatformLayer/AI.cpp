#include "AI.h"
#include "Entity.h"

#include <SDL3/SDL.h>

extern GameMemory _gameMemory;

String AI_NodeType_ToString(AINodeType nodeType)
{
	switch (nodeType)
	{
#define X(name, value) case AINodeType_##name : return Str_FromCStr(#name);
		AINodeType_VALUES()
#undef X
		default:
		{
			SDL_Log("Unknown node type");
			return Str_FromCStr("Unknown_Node_Type");
		}
	}
}

void AI_Init(GameMemory* gameMemory)
{
	AI* ai = (AI*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(AI));
	*ai = AI{};

	ai->BehaviourTreeArena = Memory::Arena_InitAllocator(
		Memory::Wrap(Memory::AllocatorType::Arena, gameMemory->PermanentArena),
		AI_NODE_ARENA_SIZE,
		Memory::AllocatorFlags::None);
	ai->NodeArray = (AINode*)ai->BehaviourTreeArena->Base;

	ai->PrefabList = nullptr;

	gameMemory->AI = ai;
}

BehaviourTreeTemplate* AI_CreateBehaviourTreeTemplate()
{
	AI* ai = (AI*)_gameMemory.AI;
	BehaviourTreeTemplate* prefab = (BehaviourTreeTemplate*)Memory::Arena_Alloc(_gameMemory.PermanentArena, sizeof(BehaviourTreeTemplate));
	*prefab = BehaviourTreeTemplate{};
	
	prefab->Next = ai->PrefabList;
	ai->PrefabList = prefab;

	prefab->Name = Str_Copy(Str_FromCStr("Behaviour_Tree"), _gameMemory.PermanentArena);
	u32* id = (u32*) & prefab->Id;
	id[0] = std::rand();
	id[1] = std::rand();

	return prefab;
}

AINode* AI_TreeTemplate_AddNode(BehaviourTreeTemplate* treeTemplate, AINodeType nodeType)
{
	if (treeTemplate->NodeCount >= MAX_AINODE_PER_TREE)
	{
		SDL_Log("Reached tree capacity (%d nodes)", MAX_AINODE_PER_TREE);
		return nullptr;
	}

	AINode* node = &treeTemplate->Nodes[treeTemplate->NodeCount];
	*node = AINode{};
	node->Index = treeTemplate->NodeCount;
	node->Type = nodeType;

	treeTemplate->NodeCount++;

	return node;
}

BehaviourTree AI_InstantiateBehaviourTree(BehaviourTreeTemplate* prefab)
{
	AI* ai = (AI*)_gameMemory.AI;
	u64 prefabSize = sizeof(AINode) * prefab->NodeCount;
	void* instanceMemory = Memory::Arena_Alloc(ai->BehaviourTreeArena, prefabSize);
	memcpy(instanceMemory, prefab->Nodes, prefabSize);

	u64 offset = (u64)instanceMemory - (u64)ai->NodeArray;
	Assert((offset % sizeof(AINode) == 0) && "Unaligned allocation. This will break indexing.")

	BehaviourTree tree{};
	tree.PrefabId = prefab->Id;
	tree.RootIndexOffset = offset/sizeof(AINode);

	return tree;
}

void AI_ResetBehaviourTree(BehaviourTree* tree)
{
	AI* ai = (AI*)_gameMemory.AI;

	BehaviourTreeTemplate* prefab = ai->PrefabList;

	while (prefab != nullptr)
	{
		if (prefab->Id == tree->PrefabId) break;
		prefab = prefab->Next;
	}

	Assert(prefab != nullptr && "Failed to find the corresponding behaviour tree prefab.");

	u64 prefabSize = sizeof(AINode) * prefab->NodeCount;
	u8* instanceMemory = (u8*)&ai->NodeArray[tree->RootIndexOffset];
	memcpy(instanceMemory, prefab->Nodes, prefabSize);

	tree->CurrentIndex = 0;
	tree->LastEvaluatedIndex = 0;
	tree->LastEvaluatedResult = AINodeResult_Ok;
}

AINodeIndex AI_EvaluateNode(Entity* entity, BehaviourTree* tree)
{
#define RETURN_OK() \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Ok; \
	return current->ParentIndex

#define RETURN_FAILED() \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Failed; \
	return current->ParentIndex

#define RETURN_CONTINUE(nextIndex) \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Continue; \
	return nextIndex

#define RETURN_YIELD() \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Yield; \
	return current->Index

#define NODE_PTR(nodeIndex) &ai->NodeArray[tree->RootIndexOffset + nodeIndex]

	AI* ai = (AI*)_gameMemory.AI;

	AINode* current = NODE_PTR(tree->CurrentIndex);
	switch (current->Type)
	{
		case AINodeType_Selector:
		{
			if (current->Selector.ActiveChildIndex == 0)
			{
				current->Selector.ActiveChildIndex = current->FirstChild;
				RETURN_CONTINUE(current->FirstChild);
			}
			else
			{
				if (tree->LastEvaluatedResult == AINodeResult_Ok)
				{
					RETURN_OK();
				}
				else if (tree->LastEvaluatedResult == AINodeResult_Failed)
				{
					AINode* activeChild = NODE_PTR(current->Selector.ActiveChildIndex);
					if (activeChild->NextSibling)
					{
						current->Selector.ActiveChildIndex = activeChild->NextSibling;
						RETURN_CONTINUE(activeChild->NextSibling);
					}
					else
					{
						RETURN_FAILED();
					}
				}
				else
				{
					Assert(false && "Invalid Behaviour!");
				}
			}
		} break;

		case AINodeType_Sequence:
		{
			if (current->Selector.ActiveChildIndex == 0)
			{
				current->Selector.ActiveChildIndex = current->FirstChild;
				RETURN_CONTINUE(current->FirstChild);
			}
			else
			{
				if (tree->LastEvaluatedResult == AINodeResult_Ok)
				{
					AINode* activeChild = NODE_PTR(current->Selector.ActiveChildIndex);
					
					if (activeChild->NextSibling)
					{
						current->Selector.ActiveChildIndex = activeChild->NextSibling;
						RETURN_CONTINUE(activeChild->NextSibling);
					}
					else
					{
						RETURN_OK();
					}
				}
				else if (tree->LastEvaluatedResult == AINodeResult_Failed)
				{
					RETURN_FAILED();
				}
				else
				{
					Assert(false && "Invalid Behaviour!");
				}
			}
		} break;

		case AINodeType_Idle:
		{
			f32 now; // TODO(yarik): Add Time::Now()

			if (current->Idle.EnterTime == 0.0f)
			{
				current->Idle.EnterTime = now;
				RETURN_YIELD();
			}
			else if (now - current->Idle.EnterTime >= current->Idle.IdleDuration)
			{
				RETURN_OK();
			}
			else
			{
				RETURN_YIELD();
			}
		} break;

		case AINodeType_Wander:
		{
			if (current->Wander.TargetWaypoint < 0)
			{
				// Pick new waypoint
			}
			else
			{
				// Move to waypoint
			}
		} break;

		default:
		{
			Assert(false && "AINoteType isn't implemented or Invalid");
		} break;
	};

#undef NODE_PTR
#undef RETURN_OK
#undef RETURN_FAILED
#undef RETURN_CONTINUE
#undef RETURN_YIELD
}

AITreeResult AI_EvaluateTree(EntityId entityId, BehaviourTree* tree)
{
	Entity* entity = Entity_Get(entityId);

	while (true)
	{
		AINodeIndex nextIndex = AI_EvaluateNode(entity, tree);
		AINodeResult result = tree->LastEvaluatedResult;
		
		if (result == AINodeResult_Ok || result == AINodeResult_Failed)
		{
			if (tree->CurrentIndex == 0)
			{
				return AITreeResult_ResetTree;
			}

			// Go to parent
		}
		else if (result == AINodeResult_Continue)
		{
			// Continue to iterate
		}
		else if (result == AINodeResult_Yield)
		{
			return AITreeResult_Yield;
		}

		tree->CurrentIndex = nextIndex;
	}
}