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
	AI* ai = (AI*)Memory::Arena_Alloc(gameMemory->PermanentArena, sizeof(AI));
	gameMemory->AI = ai;
	*ai = AI{};

	ai->BehaviourTreeArena = Memory::Arena_InitAllocator(
		Memory::Wrap(Memory::AllocatorType::Arena, gameMemory->PermanentArena),
		AI_NODE_ARENA_SIZE,
		Memory::AllocatorFlags::None);
	ai->NodeArray = (AINode*)ai->BehaviourTreeArena->Base;

	// Load existing templates
	{
		u32 fileCount = 0;
		UniIO::Path* files = UniIO::ListFiles(UniIO::Path_Format(Str_FromCStr("Assets/Data/AI"), gameMemory->FrameArena), &fileCount, gameMemory->FrameArena);

		for (u32 i = 0; i < fileCount; i++)
		{
			UniIO::Path* path = &files[i];
			
			char id[64];
			char name[64];
			if (sscanf(Str_ToCStr(path->Path, gameMemory->FrameArena), "%63[0-9]_%63[^.].btt", id, name) != 2) continue;

			char buffer[1024];
			snprintf(buffer, sizeof(buffer), "Assets/Data/AI/" STR_FMT, STR_ARG(path->Path));
			UniIO::Path fullPath = UniIO::Path_Format(Str_FromCStr(buffer), gameMemory->FrameArena);
			u64 byteCount = 0;
			u8* bytes = UniIO::File_Read(fullPath, Memory::Wrap(Memory::AllocatorType::Arena, gameMemory->FrameArena), &byteCount);
			if (byteCount < 1) continue;
			String serialized = Str((char*)bytes, byteCount);

			BehaviourTreeTemplate* treeTemplate = AI_TreeTemplate_Create();
			DeserializeBehaviourTreeTemplate(serialized, treeTemplate);
		}
	}
}

#pragma region TreeTemplates
BehaviourTreeTemplate* AI_TreeTemplate_Create()
{
	AI* ai = (AI*)g_GameMemory.AI;

	BehaviourTreeTemplate* treeTemplate = (BehaviourTreeTemplate*)Memory::Arena_Alloc(g_GameMemory.PermanentArena, sizeof(BehaviourTreeTemplate));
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
	String idString = Str_FromU64(treeTemplate->Id, g_GameMemory.FrameArena);
	
	// Delete the old file if it exists
	{
		u32 fileCount = 0;
		UniIO::Path* files = UniIO::ListFiles(UniIO::Path_Format(Str_FromCStr("Assets/Data/AI"), g_GameMemory.FrameArena), &fileCount, g_GameMemory.FrameArena);

		String idPrefix = Str_Concat(idString, Str_FromCStr("_"), g_GameMemory.FrameArena);
		for (u32 i = 0; i < fileCount; i++)
		{
			UniIO::Path* path = &files[i];
			if (Str_BeginsWith(path->Path, idPrefix))
			{
				char buffer[1024];
				snprintf(buffer, sizeof(buffer), "Assets/Data/AI/" STR_FMT, STR_ARG(path->Path));

				UniIO::Path fullPath = UniIO::Path_Format(Str_FromCStr(buffer), g_GameMemory.FrameArena);
				UniIO::File_Delete(fullPath);
			}
		}
	}

	String serialized = SerializeBehaviourTreeTemplate(treeTemplate, g_GameMemory.FrameArena);

	char buffer[1024];
	snprintf(buffer, sizeof(buffer), "Assets/Data/AI/" STR_FMT "_" STR_FMT ".btt", STR_ARG(idString), STR_ARG(treeTemplate->Name));
	UniIO::Path path = UniIO::Path_Format(Str_FromCStr(buffer), g_GameMemory.FrameArena);

	bool success = UniIO::File_Write(path, serialized.Chars, serialized.Size);

	if (success) treeTemplate->IsDirty = false;

	return success;
}

bool AI_TreeTemplate_LoadInplace(u64 id, BehaviourTreeTemplate* treeTemplate)
{
	return false;
}
#pragma endregion

BehaviourTree AI_Tree_Instantiate(BehaviourTreeTemplate* treeTemplate)
{
	AI* ai = (AI*)g_GameMemory.AI;
	u64 treeTemplateSize = sizeof(AINode) * (treeTemplate->FurthermostNodeIndex + 1);
	void* instanceMemory = Memory::Arena_Alloc(ai->BehaviourTreeArena, treeTemplateSize);
	memcpy(instanceMemory, treeTemplate->Nodes, treeTemplateSize);

	u64 offset = (u64)instanceMemory - (u64)ai->NodeArray;
	Assert((offset % sizeof(AINode) == 0) && "Unaligned allocation. This will break indexing.")

	BehaviourTree tree{};
	tree.TemplateId = treeTemplate->Id;
	tree.FurthermostNodeIndex = treeTemplate->FurthermostNodeIndex;
	tree.NodeArrayBaseIndex = offset / sizeof(AINode);
	tree.CurrentIndex = AI_ROOT_NODE_INDEX;

	return tree;
}

void AI_Tree_Reset(BehaviourTree* tree)
{
	AI* ai = (AI*)g_GameMemory.AI;

	BehaviourTreeTemplate* treeTemplate = ai->TemplateList;

	while (treeTemplate != nullptr)
	{
		if (treeTemplate->Id == tree->TemplateId) break;
		treeTemplate = treeTemplate->Next;
	}

	Assert(treeTemplate != nullptr && "Failed to find the corresponding Behaviour Tree Template.");

	if (treeTemplate->FurthermostNodeIndex > tree->FurthermostNodeIndex)
	{
		*tree = AI_Tree_Instantiate(treeTemplate);
	}
	else
	{
		u64 treeTemplateSize = sizeof(AINode) * (treeTemplate->FurthermostNodeIndex + 1);
		u8* instanceMemory = (u8*)&ai->NodeArray[tree->NodeArrayBaseIndex];
		memcpy(instanceMemory, treeTemplate->Nodes, treeTemplateSize);
		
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
			// NOTE(yarik): Return OK, if sequence doesn't have children
			if (current->FirstChild == 0)
			{
				RETURN_OK();
			}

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
			else if (now - current->Idle.EnterTime >= current->Idle.Duration)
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
			glm::vec3 entityPosition = Entity_GetWorldTransform(entity->Handle)[3];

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
				Physics_SetVelocity(entity->Handle, glm::vec3(0.0f, 0.0f, 0.0f));
				RETURN_OK();
			}
			else
			{
				glm::vec3 currentPathPoint = current->Wander.Path[current->Wander.CurrentPathPoint];
				glm::vec3 pathToPoint = currentPathPoint - entityPosition;
				f32 distanceToPoint = glm::length(pathToPoint);

				if (distanceToPoint <= AINode_Wander_DISTANCE_THRESHOLD)
				{
					// Next path point
					current->Wander.CurrentPathPoint++;
				}
				else
				{
					// Move towards current path point
					glm::vec3 direction = glm::normalize(pathToPoint);
					glm::vec3 velocity = direction * current->Wander.Speed;
					Physics_SetVelocity(entity->Handle, velocity);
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