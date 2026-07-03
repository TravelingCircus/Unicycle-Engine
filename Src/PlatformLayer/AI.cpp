#include "AI.h"
#include "Entity.h"
#include "Physics.h"
#include "Rendering.h"
#include "Navigation.h"
#include "Serialization.h"

#include <SDL3/SDL.h>

extern GameMemory g_GameMemory;

String AINodeType_ToString(AINodeType nodeType)
{
	switch (nodeType)
	{
		case AINodeType_Invalid: return Str_FromCStr("Invalid"); break;
		
		case AINodeType_Root: return Str_FromCStr("Root"); break;

#define X(name, value) case AINodeType_##name : return Str_FromCStr(#name); break;
		AINodeType_VALUES()
#undef X
		default:
		{
			SDL_Log("Unknown node type");
			return Str_FromCStr("Unknown_Node_Type");
		} break;
	}
}

void AI_Init(GameMemory* gameMemory)
{
	AI* ai = ALLOC(gameMemory->PermanentArena, AI, 1);
	gameMemory->AI = ai;
	*ai = AI{};

	ai->BehaviourTreeArena = Arena_InitAllocator(
		Wrap(AllocatorType::Arena, gameMemory->PermanentArena),
		AI_NODE_ARENA_SIZE,
		AllocatorFlags::None);
	ai->NodeArray = (AINode*)ai->BehaviourTreeArena->Base;

	// Load existing templates
	{
		Path aiDir = Path_Format(g_GameMemory.Config.DataPath);
		aiDir = Path_Append(aiDir, Path_Format(AI_DIR_NAME));

		u32 fileCount = 0;
		Path* files = Path_ListFiles(aiDir, &fileCount, gameMemory->FrameArena);

		Marker marker = Arena_Marker(gameMemory->FrameArena);

		for (u32 i = 0; i < fileCount; i++)
		{
			Path* path = &files[i];
			
			char id[64];
			char name[64];
			if (sscanf(Str_ToCStr(path->Path), "%63[0-9]_%63[^.].btt", id, name) != 2) continue;

			Path fullPath = Path_Append(aiDir, *path);
			
			u64 byteCount = 0;
			u8* bytes = File_Read(fullPath, Wrap(AllocatorType::Arena, gameMemory->FrameArena), &byteCount);
			if (byteCount < 1)
			{
				continue;
			}

			String readingData = Str((char*)bytes, byteCount);
			BehaviourTreeTemplate* treeTemplate = AI_TreeTemplate_Create();
			DeserializeFromMemory(readingData, treeTemplate, gameMemory->PermanentArena);
			treeTemplate->IsDirty = false;

			Arena_Free(gameMemory->FrameArena, marker);
		}
	}
}

#pragma region TreeTemplates
BehaviourTreeTemplate* AI_TreeTemplate_Create()
{
	AI* ai = (AI*)g_GameMemory.AI;

	BehaviourTreeTemplate* treeTemplate = ALLOC(g_GameMemory.PermanentArena, BehaviourTreeTemplate, 1);
	memset(treeTemplate, 0, sizeof(BehaviourTreeTemplate));
	
	treeTemplate->Next = ai->TemplateList;
	ai->TemplateList = treeTemplate;

	treeTemplate->Name = Str_Copy(Str_FromCStr("Behaviour Tree"), g_GameMemory.PermanentArena);
	u32* id = (u32*)&treeTemplate->Id;
	id[0] = std::rand();
	id[1] = std::rand();

	treeTemplate->Nodes[0] = AINode{};
	
	treeTemplate->Nodes[AI_ROOT_NODE_INDEX] = AINode{};
	treeTemplate->Nodes[AI_ROOT_NODE_INDEX].Type = AINodeType_Root;
	treeTemplate->Nodes[AI_ROOT_NODE_INDEX].Index = AI_ROOT_NODE_INDEX;
	
	treeTemplate->NodeCount = 2;
	treeTemplate->FurthermostNodeIndex = AI_ROOT_NODE_INDEX;
	
	treeTemplate->IsDirty = true;

	return treeTemplate;
}

AINode* AI_TreeTemplate_AddNode(BehaviourTreeTemplate* treeTemplate, AINodeType nodeType)
{
	if (treeTemplate->NodeCount >= AI_MAX_NODES_PER_TREE)
	{
		SDL_Log("Reached tree capacity (%d nodes)", AI_MAX_NODES_PER_TREE);
		return nullptr;
	}

	AINodeIndex freeSlot = AI_ROOT_NODE_INDEX + 1; // NOTE(yarik): Skip Nil and Root nodes
	while (freeSlot < AI_MAX_NODES_PER_TREE)
	{
		if (treeTemplate->Nodes[freeSlot].Type == AINodeType_Invalid)
		{
			break;
		}
		freeSlot++;
	}
	
	AINode* node = &treeTemplate->Nodes[freeSlot];
	*node = AINode{};
	node->Type = nodeType;
	node->Index = freeSlot;

	treeTemplate->NodeCount++;

	if (node->Index > treeTemplate->FurthermostNodeIndex)
	{
		treeTemplate->FurthermostNodeIndex = node->Index;
	}

	treeTemplate->IsDirty = true;

	return node;
}

void AI_TreeTemplate_RemoveNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex nodeIndex)
{
	Assert(nodeIndex > AI_ROOT_NODE_INDEX && "Can't remove Nil/Root node");

	AINode* node = &treeTemplate->Nodes[nodeIndex];
	
	if (node->Type == AINodeType_Invalid)
	{
		return;
	}

	// NOTE(yarik): Remove from hierarchy
	{
		AI_TreeTemplate_UnParentNode(treeTemplate, nodeIndex);

		// NOTE(yarik): Remove references from children
		if (node->FirstChild)
		{
			AINode* childNode = &treeTemplate->Nodes[node->FirstChild];
			while (childNode->NextSibling)
			{
				childNode->Parent = 0;
				childNode = &treeTemplate->Nodes[childNode->NextSibling];
			}
		}	
		
		node->FirstChild = 0;
	}

	node->Type = AINodeType_Invalid;

	treeTemplate->NodeCount--;

	if (node->Index == treeTemplate->FurthermostNodeIndex)
	{
		for (AINodeIndex newFurthermostIndex = node->Index-1; newFurthermostIndex >= AI_ROOT_NODE_INDEX; newFurthermostIndex--)
		{
			if (treeTemplate->Nodes[newFurthermostIndex].Type != AINodeType_Invalid)
			{
				treeTemplate->FurthermostNodeIndex = newFurthermostIndex;
				break;
			}
		}
	}

	// NOTE(yarik): Zero-out Invalid node just in case
	treeTemplate->Nodes[0] = {};

	treeTemplate->IsDirty = true;
}

bool AI_TreeTemplate_CanParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child)
{
	if (parent == child
		|| child == AI_ROOT_NODE_INDEX) // NOTE(yarik): Root node shouldn't have a parent
	{
		return false;
	}

	AINode* parentNode = &treeTemplate->Nodes[parent];
	AINode* childNode = &treeTemplate->Nodes[child];

	return parentNode->Type == AINodeType_Root
		|| parentNode->Type == AINodeType_Selector
		|| parentNode->Type == AINodeType_Sequence;
}

void AI_TreeTemplate_ParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child)
{
	Assert(AI_TreeTemplate_CanParentNode(treeTemplate, parent, child));

	AINode* childNode = &treeTemplate->Nodes[child];
	AINode* newParentNode = &treeTemplate->Nodes[parent];
	
	AI_TreeTemplate_UnParentNode(treeTemplate, child);

	// NOTE(yarik): Add to new Parent/Siblings
	{
		childNode->Parent = parent;

		if (newParentNode->FirstChild != AI_NILL_NODE_INDEX)
		{
			AINode* lastChild = &treeTemplate->Nodes[newParentNode->FirstChild];
			while (lastChild->NextSibling)
			{
				lastChild = &treeTemplate->Nodes[lastChild->NextSibling];
			}

			lastChild->NextSibling = childNode->Index;
			childNode->PrevSibling = lastChild->Index;
		}
		else
		{
			newParentNode->FirstChild = childNode->Index;
		}
	}

	// NOTE(yarik): Zero-out Invalid node just in case
	treeTemplate->Nodes[0] = {};

	treeTemplate->IsDirty = true;
}

void AI_TreeTemplate_UnParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex nodeIndex)
{
	AINode* node = &treeTemplate->Nodes[nodeIndex];
	AINode* parentNode = &treeTemplate->Nodes[node->Parent];

	// NOTE(yarik): Remove (from) old Parent/Siblings
	{
		if (parentNode->FirstChild == node->Index)
		{
			// Case: Child node is First child node
			// Case: Child node is Single child node
			parentNode->FirstChild = node->NextSibling;
		}

		// Сase: Child node is Last child node
		// Сase: Child node is In-between child node
		treeTemplate->Nodes[node->PrevSibling].NextSibling = node->NextSibling;
		treeTemplate->Nodes[node->NextSibling].PrevSibling = node->PrevSibling;
	}

	node->Parent = 0;
	node->NextSibling = 0;
	node->PrevSibling = 0;

	// NOTE(yarik): Zero-out Invalid node just in case
	treeTemplate->Nodes[0] = {};

	treeTemplate->IsDirty = true;
}

bool AI_TreeTemplate_Save(BehaviourTreeTemplate* treeTemplate)
{
	String idString = Str_FromU64(treeTemplate->Id);
	
	Path aiDir = Path_Format(g_GameMemory.Config.DataPath);
	aiDir = Path_Append(aiDir, Path_Format(AI_DIR_NAME));

	// Delete the old file if it exists
	{
		u32 fileCount = 0;
		Path* files = Path_ListFiles(aiDir, &fileCount);

		String idPrefix = Str_Concat(idString, Str_FromCStr("_"));
		for (u32 i = 0; i < fileCount; i++)
		{
			Path* path = &files[i];
			if (Str_BeginsWith(path->Path, idPrefix))
			{
				File_Delete(Path_Append(aiDir, *path));
			}
		}
	}

	String fileName = Str_Concat(idString, Str_FromCStr("_"));
	fileName = Str_Concat(fileName, treeTemplate->Name);
	fileName = Str_Concat(fileName, Str_FromCStr(".btt"));

	Path filePath = Path_Append(aiDir, Path_Format(fileName));

	bool success = SerializeToFile(filePath, treeTemplate, g_GameMemory.FrameArena);
	if (success)
	{
		treeTemplate->IsDirty = false;
	}

	return success;
}
#pragma endregion

void AI_NodeOverrides_RemoveHolesAndInvalidNodes(EntityHandle entityHandle, BehaviourTreeTemplate* treeTemplate, Arena* arena)
{
	Marker marker = Arena_Marker(arena);

	Entity* entity = Entity_Get(entityHandle);

	// Copy valid nodes to temp array
	i32 tempCount = 0;
	AINode* tempNodes = ALLOC(arena, AINode, entity->AI.NodeOverridesCount);
	for (i32 i = 0; i < ENTITY_AI_MAX_NODE_OVERRIDES_COUNT; i++)
	{
		AINode* nodeOverride = &entity->AI.NodeOverrides[i];

		bool nodeOverrideValid =
			nodeOverride->Type != AINodeType_Invalid
			&& nodeOverride->Type != AINodeType_Root
			&& nodeOverride->Index <= treeTemplate->FurthermostNodeIndex;

		if (nodeOverrideValid)
		{
			AINode* templateNode = &treeTemplate->Nodes[nodeOverride->Index];

			bool canOverride = templateNode->Overridable
				&& nodeOverride->Type == templateNode->Type
				&& nodeOverride->Index == templateNode->Index;

			if (canOverride)
			{
				tempNodes[tempCount++] = *nodeOverride;
			}
		}
	}

	// Zero-out the original array
	memset(entity->AI.NodeOverrides, 0, sizeof(AINode) * ENTITY_AI_MAX_NODE_OVERRIDES_COUNT);

	// Copy valid nodes to the original array
	entity->AI.NodeOverridesCount = tempCount;
	memcpy(entity->AI.NodeOverrides, tempNodes, sizeof(AINode) * tempCount);

	Arena_Free(arena, marker);
}

static void AI_Tree_InstantiateInPlace(BehaviourTreeTemplate* treeTemplate, AINode* treeNodes, AINode* nodeOverrides, u32 nodeOverridesCount)
{
	u64 templateNodesCount = treeTemplate->FurthermostNodeIndex + 1ULL;
	u64 templateNodesSize = sizeof(AINode) * templateNodesCount;

	// Copy BT Template nodes to BT Instance
	memcpy(treeNodes, treeTemplate->Nodes, templateNodesSize);

	// Apply AI Node Overrides
	for (i32 i = 0; i < nodeOverridesCount; i++)
	{
		AINode* nodeOverride = &nodeOverrides[i];
		AINode* treeNode = &treeNodes[nodeOverride->Index];

		bool treeNodeIsValid =
			treeNode->Type != AINodeType_Invalid
			&& treeNode->Type != AINodeType_Root;

		bool canOverride =
			treeNodeIsValid
			&& treeNode->Overridable
			&& nodeOverride->Type == treeNode->Type
			&& nodeOverride->Index == treeNode->Index
			&& nodeOverride->Index <= treeTemplate->FurthermostNodeIndex;

		if (canOverride)
		{
			treeNode->Data = nodeOverride->Data;
		}
	}
}

BehaviourTree AI_Tree_Instantiate(BehaviourTreeTemplate* treeTemplate, AINode* nodeOverrides, u32 nodeOverridesCount)
{
	AI* ai = (AI*)g_GameMemory.AI;

	u64 templateNodesCount = treeTemplate->FurthermostNodeIndex + 1ULL;
	AINode* treeNodes = ALLOC(ai->BehaviourTreeArena, AINode, templateNodesCount);

	u64 offset = (u64)treeNodes - (u64)ai->NodeArray;
	Assert((offset % sizeof(AINode) == 0) && "Unaligned allocation. This will break indexing.");

	AI_Tree_InstantiateInPlace(treeTemplate, treeNodes, nodeOverrides, nodeOverridesCount);

	BehaviourTree tree{};
	tree.TemplateId = treeTemplate->Id;
	tree.FurthermostNodeIndex = treeTemplate->FurthermostNodeIndex;
	tree.NodeArrayBaseIndex = offset / sizeof(AINode);
	tree.CurrentIndex = AI_ROOT_NODE_INDEX;

	return tree;
}

void AI_Tree_Reset(BehaviourTree* tree, AINode* nodeOverrides, u32 nodeOverridesCount)
{
	AI* ai = (AI*)g_GameMemory.AI;

	BehaviourTreeTemplate* treeTemplate = ai->TemplateList;

	while (treeTemplate != nullptr)
	{
		if (treeTemplate->Id == tree->TemplateId)
		{
			break;
		}
		treeTemplate = treeTemplate->Next;
	}

	Assert(treeTemplate != nullptr && "Failed to find the corresponding Behaviour Tree Template.");

	if (treeTemplate->FurthermostNodeIndex > tree->FurthermostNodeIndex)
	{
		*tree = AI_Tree_Instantiate(treeTemplate, nodeOverrides, nodeOverridesCount);
	}
	else
	{
		AINode* treeNodes = &ai->NodeArray[tree->NodeArrayBaseIndex];

		AI_Tree_InstantiateInPlace(treeTemplate, treeNodes, nodeOverrides, nodeOverridesCount);
		
		tree->FurthermostNodeIndex = treeTemplate->FurthermostNodeIndex;
		tree->CurrentIndex = AI_ROOT_NODE_INDEX;
		tree->LastEvaluatedIndex = 0;
		tree->LastEvaluatedResult = AINodeResult_Ok;
	}
}

AINodeIndex AI_Node_Evaluate(Entity* entity, BehaviourTree* tree)
{
#define RETURN_OK() \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Ok; \
	return current->Type == AINodeType_Root ? current->Index : current->Parent

#define RETURN_FAILED() \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Failed; \
	return current->Type == AINodeType_Root ? current->Index : current->Parent

#define RETURN_CONTINUE(nextIndex) \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Continue; \
	return nextIndex

#define RETURN_YIELD() \
	tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Yield; \
	return current->Index

#define NODE_PTR(nodeIndex) &ai->NodeArray[tree->NodeArrayBaseIndex + nodeIndex]

	AI* ai = (AI*)g_GameMemory.AI;

	AINode* current = NODE_PTR(tree->CurrentIndex);
	switch (current->Type)
	{
		case AINodeType_Root:
		{
			Assert(current->Index == AI_ROOT_NODE_INDEX);
			Assert(current->Parent == 0);
			Assert(current->NextSibling == 0);
			Assert(current->PrevSibling == 0);			
			Assert(current->FirstChild != 1);

			if (current->FirstChild > AI_ROOT_NODE_INDEX)
			{
				RETURN_CONTINUE(current->FirstChild);
			}
			else
			{
				RETURN_OK();
			}
		} break;

		case AINodeType_Selector:
		{
			// NOTE(yarik): Return FAILED, if selector doesn't have children
			if (current->FirstChild == 0)
			{
				RETURN_FAILED();
			}

			if (current->Data.Selector.ActiveChildIndex == 0)
			{
				current->Data.Selector.ActiveChildIndex = current->FirstChild;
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
					AINode* activeChild = NODE_PTR(current->Data.Selector.ActiveChildIndex);
					if (activeChild->NextSibling)
					{
						current->Data.Selector.ActiveChildIndex = activeChild->NextSibling;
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
			// NOTE(yarik): Return OK, if sequence doesn't have children
			if (current->FirstChild == 0)
			{
				RETURN_OK();
			}

			if (current->Data.Sequence.ActiveChildIndex == 0)
			{
				current->Data.Sequence.ActiveChildIndex = current->FirstChild;
				RETURN_CONTINUE(current->FirstChild);
			}
			else
			{
				if (tree->LastEvaluatedResult == AINodeResult_Ok)
				{
					AINode* activeChild = NODE_PTR(current->Data.Sequence.ActiveChildIndex);
					
					if (activeChild->NextSibling)
					{
						current->Data.Sequence.ActiveChildIndex = activeChild->NextSibling;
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
			// TODO(yarik): Use DeltaTime here
			f32 now = std::chrono::duration<float>(std::chrono::steady_clock::now().time_since_epoch()).count(); // TODO(yarik): Replace with something sane (Time::Now(), for example)

			if (current->Data.Idle.EnterTime == 0.0f)
			{
				current->Data.Idle.EnterTime = now;
				RETURN_YIELD();
			}
			else if (now - current->Data.Idle.EnterTime >= current->Data.Idle.Duration)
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
			glm::vec3 entityPosition = Entity_BuildWorldTRS(entity->Handle)[3];

			if (!current->Data.Wander.WaypointUpdated)
			{
				// NOTE(yarik): Assign random waypoint from all available, except entity->AI.CurrentWaypoint
				do
				{
					// TODO(yarik): Replace with better random generator
					current->Data.Wander.TargetWaypoint = std::rand() % current->Data.Wander.WaypointCount;
				} while (current->Data.Wander.TargetWaypoint == entity->AI.CurrentWaypoint);

				// Update TargetWaypoint and build Path to it
				Entity* targetWaypoint = Entity_Get(current->Data.Wander.Waypoints[current->Data.Wander.TargetWaypoint]);
				glm::vec3 targetPosition = targetWaypoint->WorldTRS[3];
				Navigation_FindPath(entityPosition, targetPosition, entity->AI.Path, &entity->AI.PathCount, ENTITY_AI_MAX_PATH_COUNT);
				entity->AI.CurrentPathPoint = 1;

				current->Data.Wander.WaypointUpdated = true;
			}

			// NOTE(yarik): Draw path to target waypoint
			for (i32 i = 0; i < entity->AI.PathCount - 1; i++)
			{
				glm::vec3 start = entity->AI.Path[i];
				glm::vec3 end = entity->AI.Path[i + 1];

				Debug_Line(start, end, red);
			}

			if (entity->AI.CurrentPathPoint == entity->AI.PathCount)
			{
				// Finish Wandering
				entity->AI.CurrentWaypoint = current->Data.Wander.TargetWaypoint;
				Physics_SetVelocity(entity->Rigidbody.Ptr, glm::vec3(0.0f, 0.0f, 0.0f));
				RETURN_OK();
			}
			else
			{
				glm::vec3 currentPathPoint = entity->AI.Path[entity->AI.CurrentPathPoint];
				glm::vec3 pathToPoint = currentPathPoint - entityPosition;
				f32 distanceToPoint = glm::length(pathToPoint);

				if (distanceToPoint <= AINode_Wander_DISTANCE_THRESHOLD)
				{
					// Next path point
					entity->AI.CurrentPathPoint++;
				}
				else
				{
					// Move towards current path point
					glm::vec3 direction = glm::normalize(pathToPoint);
					glm::vec3 velocity = direction * current->Data.Wander.Speed;
					Physics_SetVelocity(entity->Rigidbody.Ptr, velocity);
				}
				
				RETURN_YIELD();
			}
		} break;

		default:
		{
			Assert(false && "AINoteType isn't implemented or is Invalid");
		} break;
	};

#undef NODE_PTR
#undef RETURN_OK
#undef RETURN_FAILED
#undef RETURN_CONTINUE
#undef RETURN_YIELD
}

AITreeResult AI_Tree_Evaluate(EntityHandle entityId, BehaviourTree* tree)
{
	Assert(tree->CurrentIndex >= AI_ROOT_NODE_INDEX);

	Entity* entity = Entity_Get(entityId);

	while (true)
	{
		AINodeIndex nextIndex = AI_Node_Evaluate(entity, tree);
		AINodeResult result = tree->LastEvaluatedResult;
		
		if (result == AINodeResult_Ok || result == AINodeResult_Failed)
		{
			if (nextIndex == AI_ROOT_NODE_INDEX)
			{
				AI* ai = (AI*)g_GameMemory.AI;
				AINode* nextNode = &ai->NodeArray[tree->NodeArrayBaseIndex + nextIndex];
				Assert(nextNode->Type == AINodeType_Root);
				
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