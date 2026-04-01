#include "AI.h"
#include "Entity.h"
#include "Physics.h"
#include "Rendering.h"
#include "Navigation.h"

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
	*prefab = BehaviourTreeTemplate{};//FIXME
	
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
	//node->NextSibling = node->Index;
	//node->PrevSibling = node->Index;
	node->Type = nodeType;

	treeTemplate->NodeCount++;

	return node;
}

bool AI_TreeTemplate_CanParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child)
{
	if (parent == child) return false;
	if (child == 0) return false; //root can not have a parent

	AINode* parentNode = &treeTemplate->Nodes[parent];
	AINode* childNode = &treeTemplate->Nodes[child];

	if (parentNode->Type != AINodeType_Selector && parentNode->Type != AINodeType_Sequence) return false;

	return true;
}

void AI_TreeTemplate_ParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child)
{
	Assert(AI_TreeTemplate_CanParentNode(treeTemplate, parent, child));

	AINode* parentNode = &treeTemplate->Nodes[parent];
	AINode* childNode = &treeTemplate->Nodes[child];

	//TODO FIXME handle case where there is only one child
	childNode->Parent = parentNode->Index;
	//// Remove from old list
	//{
	//	AINode* prev = &treeTemplate->Nodes[childNode->PrevSibling];
	//	AINode* next = &treeTemplate->Nodes[childNode->NextSibling];
	//	prev->NextSibling = next->Index;
	//	next->PrevSibling = prev->Index;
	//}
	//
	//childNode->Parent = parentNode->Index;
	//
	//// Add to new list
	//{
	//	AINode* prev = &treeTemplate->Nodes[treeTemplate->Nodes[parentNode->FirstChild].PrevSibling];
	//	AINode* next = &treeTemplate->Nodes[treeTemplate->Nodes[parentNode->FirstChild].NextSibling];
	//	prev->NextSibling = child;
	//	next->PrevSibling = child;
	//}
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
	tree.TemplateId = prefab->Id;
	tree.NodeCount = prefab->NodeCount;
	tree.RootIndexOffset = offset/sizeof(AINode);

	return tree;
}

void AI_ResetBehaviourTree(BehaviourTree* tree)
{
	AI* ai = (AI*)_gameMemory.AI;

	BehaviourTreeTemplate* prefab = ai->PrefabList;

	while (prefab != nullptr)
	{
		if (prefab->Id == tree->TemplateId) break;
		prefab = prefab->Next;
	}

	Assert(prefab != nullptr && "Failed to find the corresponding behaviour tree prefab.");
	Assert(prefab->NodeCount == tree->NodeCount && "Behaviour Tree Prefab NodeCount changed and no longer viable to reset a Tree."); //FIXME instantiate new template version and point to it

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
	return current->Parent

#define RETURN_FAILED() \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Failed; \
	return current->Parent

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
			if (current->Sequence.ActiveChildIndex == 0)
			{
				current->Sequence.ActiveChildIndex = current->FirstChild;
				RETURN_CONTINUE(current->FirstChild);
			}
			else
			{
				if (tree->LastEvaluatedResult == AINodeResult_Ok)
				{
					AINode* activeChild = NODE_PTR(current->Sequence.ActiveChildIndex);
					
					if (activeChild->NextSibling)
					{
						current->Sequence.ActiveChildIndex = activeChild->NextSibling;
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
			f32 now = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count(); // TODO(yarik): Replace with something sane (Time::Now(), for example)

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
			glm::vec3 entityPosition = Entity_GetWorldTransform(entity->FirstChild)[3];

			if (!current->Wander.WaypointUpdated)
			{
				// NOTE(yarik): Assign random waypoint from all available, except entity->AI.CurrentWaypoint
				do
				{
					// TODO(yarik): Replace with better random generator
					current->Wander.TargetWaypoint = std::rand() % entity->AI.WaypointsCount;
				} while (current->Wander.TargetWaypoint == entity->AI.CurrentWaypoint);

				// Update TargetWaypoint and build Path to it
				glm::vec3 targetWaypoint = entity->AI.Waypoints[current->Wander.TargetWaypoint];
				Navigation_FindPath(entityPosition, targetWaypoint, current->Wander.Path, &current->Wander.PathCount, AINode_Wander_MAX_PATH_COUNT);
				current->Wander.CurrentPathPoint = 1;

				current->Wander.WaypointUpdated = true;
			}

			// NOTE(yarik): Draw path to target waypoint
			for (i32 i = 0; i < current->Wander.PathCount - 1; i++)
			{
				glm::vec3 start = current->Wander.Path[i];
				glm::vec3 end = current->Wander.Path[i + 1];

				Debug_Line(start, end, red);
			}

			if (current->Wander.CurrentPathPoint == current->Wander.PathCount)
			{
				// Finish Wandering
				entity->AI.CurrentWaypoint = current->Wander.TargetWaypoint;
				Physics_SetVelocity(entity->FirstChild, glm::vec3(0.0f, 0.0f, 0.0f));
				RETURN_OK();
			}
			else
			{
				glm::vec3 currentPathPoint = current->Wander.Path[current->Wander.CurrentPathPoint];
				glm::vec3 pathToPoint = currentPathPoint - entityPosition;
				f32 distanceToPoint = glm::length(pathToPoint);

				if (distanceToPoint <= current->Wander.DistanceThreshold)
				{
					// Next path point
					current->Wander.CurrentPathPoint++;
				}
				else
				{
					// Move towards current path point
					glm::vec3 direction = glm::normalize(pathToPoint);
					glm::vec3 velocity = direction * current->Wander.Speed;
					Physics_SetVelocity(entity->FirstChild, velocity * _gameMemory.DeltaTimeSeconds);
				}
				
				RETURN_YIELD();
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