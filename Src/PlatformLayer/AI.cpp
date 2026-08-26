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
		case AINodeType_Invalid: return STR("Invalid"); break;
		
		case AINodeType_Root: return STR("Root"); break;

#define X(name, value) case AINodeType_##name : return STR(#name); break;
		AINodeType_VALUES()
#undef X
		
		default:
		{
			SDL_Log("Unknown node type");
			return STR("Unknown_Node_Type");
		} break;
	}
}

String InteractType_ToString(InteractType type)
{
	switch (type)
	{
		case InteractType_Invalid: return STR("Invalid"); break;

	#define X(name, value) case InteractType_##name : return STR(#name); break;
			InteractType_VALUES()
	#undef X

		default:
		{
			SDL_Log("Unknown type");
			return STR("Unknown_Type");
		} break;
	}
}

void AI_Init(GameMemory* gameMemory)
{
	AI* ai = ALLOC(gameMemory->PermanentArena, AI, 1);
	gameMemory->AI = ai;
	*ai = AI{};

	ai->PlanPool = Pool_InitAllocator(
		Wrap(AllocatorType::Arena, gameMemory->PermanentArena),
		sizeof(AIPlan), 32);

	ai->BehaviourTreeArena = Arena_InitAllocator(
		Wrap(AllocatorType::Arena, gameMemory->PermanentArena),
		AI_NODE_ARENA_SIZE,
		AllocatorFlags::None);
	ai->NodeArray = (AINode*)ai->BehaviourTreeArena->Base;

	// Load existing templates
	{
		Arena* frameArena = g_GameMemory.FrameArena;

		PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);
		String aiDir = Path_Format(frameArena, pathStyle, "%S/" AI_DIR_NAME, g_GameMemory.Config.DataPath);

		u64 fileCount = 0;
		String* files = Path_ListFiles(aiDir, &fileCount, frameArena);

		Marker marker = Arena_Marker(frameArena);

		for (u32 i = 0; i < fileCount; i++)
		{
			String fileName = files[i];
			
			char id[64];
			char name[64];
			if (sscanf(Str_ToCStr(fileName), "%63[0-9]_%63[^.].btt", id, name) != 2)
			{
				continue;
			}

			String filePath = Path_Format(frameArena, pathStyle, "%S/%S", aiDir, fileName);

			String readingData = File_Read(filePath, frameArena);
			if (readingData.Size < 1)
			{
				continue;
			}

			BehaviourTreeTemplate* treeTemplate = AI_TreeTemplate_Create();
			DeserializeFromMemory(readingData, treeTemplate, gameMemory->PermanentArena);
			treeTemplate->IsDirty = false;

			Arena_Free(frameArena, marker);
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

	treeTemplate->Name = Str_Copy(STR("Behaviour Tree"), g_GameMemory.PermanentArena);
	treeTemplate->Id = Random_U64();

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
	Arena* frameArena = g_GameMemory.FrameArena;

	String idPrefix = Str_Format(frameArena, "%S_", Str_FromU64(treeTemplate->Id));
	
	PathStyle pathStyle = Path_GetStyle(g_GameMemory.Config.DataPath);
	String aiDir = Path_Format(frameArena, pathStyle, "%S/" AI_DIR_NAME, g_GameMemory.Config.DataPath);

	// Delete the old file if it exists
	{
		u64 fileCount = 0;
		String* files = Path_ListFiles(aiDir, &fileCount, frameArena);

		for (u32 i = 0; i < fileCount; i++)
		{
			String fileName = files[i];
			if (Str_BeginsWith(fileName, idPrefix))
			{
				String filePath = Path_Format(frameArena, pathStyle, "%S/%S", aiDir, fileName);
				File_Delete(filePath);
			}
		}
	}

	String filePath = Path_Format(frameArena, pathStyle, "%S/%S%S.btt", aiDir, idPrefix, treeTemplate->Name);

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
	{tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Ok; \
	return current->Type == AINodeType_Root ? current->Index : current->Parent;}

#define RETURN_FAILED() \
	{tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Failed; \
	return current->Type == AINodeType_Root ? current->Index : current->Parent;}

#define RETURN_CONTINUE(nextIndex) \
	{tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Continue; \
	return nextIndex;}

#define RETURN_YIELD() \
	{tree->LastEvaluatedIndex = current->Index; \
	tree->LastEvaluatedResult = AINodeResult_Yield; \
	return current->Index;}

#define NODE_PTR(nodeIndex) &ai->NodeArray[tree->NodeArrayBaseIndex + nodeIndex]

	AI* ai = (AI*)g_GameMemory.AI;
	World* world = (World*)g_GameMemory.World;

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
			f32 now = SDL_GetTicks() / 1000.0f;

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

		case AINodeType_Move:
		{
			glm::vec3 entityPosition = entity->WorldTRS[3];

			switch (current->Data.Move.State)
			{
				case 0: // Init
				{
					Entity* target = Entity_Get(tree->Blackboard[current->Data.Move.Target].Entity);
					if (target->Handle == ENTITY_NIL_HANDLE) RETURN_FAILED();
					glm::vec3 targetPosition = target->Transform.Position;

					Navigation_FreePath(&entity->AI.CurrentPath);
					entity->AI.CurrentPath = Navigation_FindPath(entityPosition, targetPosition);
					entity->AI.CurrentPathPoint = 1;
					current->Data.Move.State = 1;
					RETURN_YIELD();
				}break;

				case 1: // Loop
				{
					if (entity->AI.CurrentPathPoint == entity->AI.CurrentPath.Count)
					{
						// Finish Wandering
						Physics_SetVelocity(entity->Rigidbody.Ptr, glm::vec3(0.0f, 0.0f, 0.0f));
						current->Data.Move.State = 0;
						RETURN_OK();
					}
					else
					{
						glm::vec3 currentPathPoint = entity->AI.CurrentPath.Positions[entity->AI.CurrentPathPoint];
						glm::vec3 pathToPoint = currentPathPoint - entityPosition;
						f32 distanceToPoint = glm::length(pathToPoint);

						if (distanceToPoint <= AINode_Move_DISTANCE_THRESHOLD)
						{
							// Next path point
							entity->AI.CurrentPathPoint++;
						}
						else
						{
							// Move towards current path point
							glm::vec3 direction = glm::normalize(pathToPoint);
							glm::vec3 velocity = direction * current->Data.Move.Speed;
							Physics_SetVelocity(entity->Rigidbody.Ptr, velocity);
						}

						RETURN_YIELD();
					}
				}break;
			}

		} break;

		case AINodeType_Random:
		{
			if (current->Data.Random.State == 0)
			{
				current->Data.Random.LastIndex = Random_U64() % current->Data.Random.OptionCount;
			}

			current->Data.Random.State = 1;
			
			if (current->Data.Random.OptionCount < 1)
			{
				RETURN_FAILED();
			}
			if (current->Data.Random.OptionCount == 1)
			{
				tree->Blackboard[current->Data.Random.Variable] = current->Data.Random.Options[0];
				RETURN_OK();
			}

			u32 idx = Random_U64() % current->Data.Random.OptionCount;
			if (idx == current->Data.Random.LastIndex)
			{
				idx = (idx + 1) % current->Data.Random.OptionCount;
			}
			tree->Blackboard[current->Data.Random.Variable] = current->Data.Random.Options[idx];

			current->Data.Random.LastIndex = idx;

			RETURN_OK();

		}break;

		case AINodeType_Interact:
		{
			Entity* interact = Entity_Get(tree->Blackboard[current->Data.Interact.Target].Entity);
			if (interact->Handle == ENTITY_NIL_HANDLE || interact->Type != EntityType_Interact)
			{
				RETURN_FAILED();
			}

			switch (interact->Data.Interact.Type)
			{
				case InteractType_Door:
				{
					Entity* door = Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity);
					if (door->Handle == ENTITY_NIL_HANDLE || door->Type != EntityType_Door)
					{
						RETURN_FAILED();
					}

					bool shouldOpen = current->Data.Interact.Params[0].Bool;

					while (door->Data.Door.IsOpen != shouldOpen)
					{
						door->Data.Door.ShouldChangeState = true;
						RETURN_YIELD();
					}

					RETURN_OK();
				}break;

				default:
					RETURN_FAILED();
			}
		}break;

		case AINodeType_Take:
		{
			if (Entity_Get(entity->HeldProp)->Handle != ENTITY_NIL_HANDLE)
			{
				RETURN_FAILED();
			}

			Entity* prop = Entity_Get(tree->Blackboard[current->Data.Take.SourceVariable].Entity);
			if (prop->Handle == ENTITY_NIL_HANDLE || prop->Type != EntityType_Prop)
			{
				RETURN_FAILED();
			}

			switch (current->Data.Take.State)
			{
				case 0: // Init
				{
					Transform pose = Entity_GetWorldPose(prop->Handle);

					Entity_Hierarchy_InsertAsLastChild(prop->Handle, entity->Handle);

					Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Kinematic);
					Physics_SetVelocity(prop->Rigidbody.Ptr, glm::vec3(0));

					current->Data.Take.StartTime = SDL_GetTicks() / 1000.0f;
					current->Data.Take.StartPosition = pose.Position;
					current->Data.Take.StartRotation = pose.Rotation;
					current->Data.Take.State = 1;
					RETURN_YIELD();
				} break;

				case 1: // Animation Loop
				{
					f32 t = ((SDL_GetTicks() / 1000.0f) - current->Data.Take.StartTime) / 2.0f;

					if (t < 1)
					{
						Physics_Teleport(prop->Rigidbody.Ptr,
							glm::mix(current->Data.Take.StartPosition, glm::vec3(entity->WorldTRS* glm::vec4(0, 1, -0.5f, 1)), t),
							glm::slerp(current->Data.Take.StartRotation, entity->Transform.Rotation, t)
						);

						RETURN_YIELD();
					}
					else
					{
						Physics_Teleport(prop->Rigidbody.Ptr,
							glm::vec3(entity->WorldTRS* glm::vec4(0, 1, -0.5f, 1)),
							entity->Transform.Rotation
						);

						//Physics_RemoveRigidbody(prop->Rigidbody.Ptr);
						//prop->Rigidbody.Ptr = nullptr;
						Physics_Pause(prop->Rigidbody.Ptr);

						entity->HeldProp = prop->Handle;
						current->Data.Take.State = 0;
						RETURN_OK();
					}
				} break;

				default:
					RETURN_FAILED();
			}
		} break;

		case AINodeType_Drop:
		{
			Entity* prop = Entity_Get(entity->HeldProp);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				RETURN_FAILED();
			}

			Transform pose = Entity_GetWorldPose(prop->Handle);
			Entity_Hierarchy_InsertAsLastChild(prop->Handle, world->Root);

			Physics_Teleport(prop->Rigidbody.Ptr, pose.Position, pose.Rotation);
			Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Dynamic);
			Physics_UnPause(prop->Rigidbody.Ptr);

			//Physics_AddRigidbody(prop->Handle);
			
			entity->HeldProp = ENTITY_NIL_HANDLE;
			RETURN_OK();
		} break;

		case AINodeType_Find:
		{
			EntityHandle best = ENTITY_NIL_HANDLE;
			f32 bestDistance = FLT_MAX;

			EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
			while (Entity_IteratorNext(&iterator))
			{
				Entity* candidate = Entity_Get(iterator.Current);

				if (candidate->Type != current->Data.Find.EntityType)
				{
					continue;
				}

				switch (candidate->Type)
				{
					case EntityType_Prop:
					{
						if (candidate->Data.Prop.Type != current->Data.Find.Filters.Prop.Type)
						{
							continue;
						}
					} break;

					default:
						break;
				}

				f32 distance = glm::length(entity->WorldTRS[3] - candidate->WorldTRS[3]);
				if (distance < bestDistance)
				{
					bestDistance = distance;
					best = candidate->Handle;
				}

				// FUTURE(nashik): We could yield here after some number of candidates, and pick up in the next frame to avoid frame drops
			}

			if (Entity_Get(best)->Handle == ENTITY_NIL_HANDLE)
			{
				RETURN_FAILED();
			}
			else
			{
				tree->Blackboard[current->Data.Find.StoreVariable].Entity = best;
				RETURN_OK();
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


AIAction* AI_CollectAvailableActions(EntityHandle entityHandle, Arena* arena, u64* outActionCount)
{
	AIAction* actions = ALLOC(arena, AIAction, 128);

	Entity* entity = Entity_Get(entityHandle);

#define ADD_ACTION(action) actions[*outActionCount++] = action

	// Add Unique Actions
	{
		// Idle
		{
			AIAction idle = AIAction{};
			idle.Type = AIActionType_Idle;
			idle.Idle.Duration = 1.0f;
			ADD_ACTION(idle);
		}
	}

	EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
	while (Entity_IteratorNext(&iterator))
	{
		Entity* currentEntity = Entity_Get(iterator.Current);
		if (currentEntity->Handle == entity->Handle
			|| currentEntity->Type == EntityType_Nil
			|| currentEntity->Type == EntityType_Root
			|| currentEntity->Type == EntityType_Geometry)
		{
			continue;
		}

		AIAction move = AIAction{};
		move.Type = AIActionType_Move;
		move.Move.TargetPosition = currentEntity->WorldTRS[3];
		ADD_ACTION(move);

		switch (currentEntity->Type)
		{
		case EntityType_Interact:
		{
			switch (currentEntity->Data.Interact.Type)
			{
			case InteractType_Door:
			{
				Entity* door = Entity_Get(currentEntity->Data.Interact.ParamsStatic[0].Entity);

				AIFact precondition = AIFact{};
				precondition.Type = AIFactType_Entity_Position;
				precondition.Entity_Position.DistanceThreshold = 2.0f;
				precondition.Entity_Position.Position = currentEntity->WorldTRS[3];

				AIAction interact = AIAction{};
				interact.Type = AIActionType_Interact;
				interact.Interact.Target = currentEntity->Handle;
				interact.Interact.Params[0].Bool = !door->Data.Door.IsOpen;
				interact.Preconditions[interact.PreconditionCount++] = precondition;
				ADD_ACTION(interact);
			}
			break;
			}
		}
		break;

		case EntityType_Prop:
		{
			// Take Prop
			{
				AIFact precondition = AIFact{};
				precondition.Type = AIFactType_Entity_Position;
				precondition.Entity_Position.DistanceThreshold = 2.0f;
				precondition.Entity_Position.Position = currentEntity->WorldTRS[3];

				AIAction takeProp = AIAction{};
				takeProp.Type = AIActionType_TakeProp;
				takeProp.Preconditions[takeProp.PreconditionCount++] = precondition;
				takeProp.TakeProp.Prop = currentEntity->Handle;
				ADD_ACTION(takeProp);
			}
		}
		break;

		default:
			break;
		}
	}

	for (u32 i = 1; i < PropType_COUNT; i++)
	{
		PropType propType = (PropType)i;

		// Drop Prop
		{
			AIFact precondition = AIFact{};
			precondition.Type = AIFactType_Entity_HasProp;
			precondition.Entity_HasProp.PropType = propType;

			AIAction dropProp = AIAction{};
			dropProp.Type = AIActionType_DropProp;
			dropProp.Preconditions[dropProp.PreconditionCount++] = precondition;
			ADD_ACTION(dropProp);
		}
	}

#undef ADD_ACTION

	return actions;
}

bool AI_Planner_DevisePlanFor(EntityHandle entityHandle)
{
	AI* ai = (AI*)g_GameMemory.AI;

	u64 availableActionCount = 0;
	AIAction* availableActions = AI_CollectAvailableActions(entityHandle, g_GameMemory.FrameArena, &availableActionCount);
	
	Entity* box = Entity_Get(ENTITY_NIL_HANDLE);
	{
		EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
		while (Entity_IteratorNext(&iterator))
		{
			Entity* currentEntity = Entity_Get(iterator.Current);
			if (currentEntity->Type == EntityType_Prop
				&& currentEntity->Data.Prop.Type == PropType_CardboardBox)
			{
				box = currentEntity;
				break;
			}
		}
	}

	Entity* interact = Entity_Get(ENTITY_NIL_HANDLE);
	{
		EntityIterator iterator = Entity_Iterator(EntityIteratorType_Linear);
		while (Entity_IteratorNext(&iterator))
		{
			Entity* currentEntity = Entity_Get(iterator.Current);
			if (currentEntity->Type == EntityType_Interact)
			{
				interact = currentEntity;
				break;
			}
		}
	}

	AIAction action1 = AIAction{};
	{
		action1.Type = AIActionType_Move;
		//action1.Move.Speed = 2.5f;
		action1.Move.TargetPosition = box->WorldTRS[3];
	}

	AIAction action2 = AIAction{};
	{
		AIFact precondition = AIFact{};
		precondition.Type = AIFactType_Entity_Position;
		precondition.Entity_Position.DistanceThreshold = 2.0f;
		precondition.Entity_Position.Position = box->WorldTRS[3];

		action2.Type = AIActionType_TakeProp;
		action2.Preconditions[action2.PreconditionCount++] = precondition;
		action2.TakeProp.Prop = box->Handle;
	}

	AIAction action3 = AIAction{};
	{
		action3.Type = AIActionType_Move;
		//action3.Move.Speed = 1.5f;
		action3.Move.TargetPosition = glm::vec3(0.0f);
	}

	AIAction action4 = AIAction{};
	{
		AIFact precondition = AIFact{};
		precondition.Type = AIFactType_Entity_HasProp;
		precondition.Entity_HasProp.PropType = PropType_CardboardBox;

		action4.Type = AIActionType_DropProp;
		action4.Preconditions[action4.PreconditionCount++] = precondition;
	}

	AIAction action5 = AIAction{};
	{
		action5.Type = AIActionType_Idle;
		action5.Idle.Duration = 1.0f;
	}

	AIAction action6 = AIAction{};
	{
		action6.Type = AIActionType_Move;
		//action6.Move.Speed = 2.5f;
		action6.Move.TargetPosition = interact->WorldTRS[3];
	}

	AIAction action7 = AIAction{};
	{
		AIFact precondition = AIFact{};
		precondition.Type = AIFactType_Entity_Position;
		precondition.Entity_Position.DistanceThreshold = 2.0f;
		precondition.Entity_Position.Position = interact->WorldTRS[3];

		action7.Type = AIActionType_Interact;
		action7.Interact.Target = interact->Handle;
		action7.Interact.Params[0].Bool = !Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity)->Data.Door.IsOpen;
		action7.Preconditions[action7.PreconditionCount++] = precondition;
	}

	Entity* entity = Entity_Get(entityHandle);

	if (!entity->AI.Plan)
	{
		entity->AI.Plan = (AIPlan*)Pool_Alloc(ai->PlanPool, sizeof(AIPlan));
	}

	MemoryZero(entity->AI.Plan, sizeof(AIPlan));
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action1;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action2;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action3;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action4;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action5;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action6;
	entity->AI.Plan->Actions[entity->AI.Plan->ActionCount++] = action7;

	return true;
}

static bool AI_CheckPrecondition(AIFact* precondition, Entity* entity)
{
	switch (precondition->Type)
	{
		case AIFactType_Entity_Position:
		{
			glm::vec3 targetPosition = precondition->Entity_Position.Position;
			glm::vec3 entityPosition = entity->WorldTRS[3];

			return glm::length(targetPosition - entityPosition) <= precondition->Entity_Position.DistanceThreshold;
		}
		break;

		case AIFactType_Entity_HasProp:
		{
			Entity* prop = Entity_Get(entity->HeldProp);
			
			return prop->Handle != ENTITY_NIL_HANDLE
				&& prop->Data.Prop.Type == precondition->Entity_HasProp.PropType;
		}
		break;
	}
}

enum AI_PlayActionResult
{
	AI_PlayActionResult_Success,
	AI_PlayActionResult_Failure,
	AI_PlayActionResult_Yield,
};

static AI_PlayActionResult AI_PlayAction(AIAction* action, AIPlan* plan, Entity* entity)
{
	World* world = (World*)g_GameMemory.World;

	AIActionTransientState* transientState = &plan->CurrentAction.Transient;

	switch (action->Type)
	{
		case AIActionType_Idle:
		{
			f32 seconds = SDL_GetTicks() / 1000.0f;

			if (transientState->Idle.EnterTime == 0.0f)
			{
				transientState->Idle.EnterTime = seconds;
				return AI_PlayActionResult_Yield;
			}
			else if (seconds - transientState->Idle.EnterTime >= action->Idle.Duration)
			{
				return AI_PlayActionResult_Success;
			}
			else
			{
				return AI_PlayActionResult_Yield;
			}
		}
		break;

		case AIActionType_Move:
		{
			glm::vec3 entityPosition = entity->WorldTRS[3];

			switch (plan->CurrentAction.State)
			{
				case 0: // Init
				{
					glm::vec3 targetPosition = action->Move.TargetPosition;

					Navigation_FreePath(&entity->AI.CurrentPath);
					entity->AI.CurrentPath = Navigation_FindPath(entityPosition, targetPosition);
					entity->AI.CurrentPathPoint = 1;

					plan->CurrentAction.State = 1;
					return AI_PlayActionResult_Yield;
				}
				break;

				case 1: // Loop
				{
					if (entity->AI.CurrentPathPoint == entity->AI.CurrentPath.Count)
					{
						// Finish Wandering
						Physics_SetVelocity(entity->Rigidbody.Ptr, glm::vec3(0.0f, 0.0f, 0.0f));
						
						return AI_PlayActionResult_Success;
					}
					else
					{
						glm::vec3 currentPathPoint = entity->AI.CurrentPath.Positions[entity->AI.CurrentPathPoint];
						glm::vec3 pathToPoint = currentPathPoint - entityPosition;
						f32 distanceToPoint = glm::length(pathToPoint);

						if (distanceToPoint <= AINode_Move_DISTANCE_THRESHOLD)
						{
							// Next path point
							entity->AI.CurrentPathPoint++;
						}
						else
						{
							// Move towards current path point
							glm::vec3 direction = glm::normalize(pathToPoint);
							glm::vec3 velocity = direction * entity->MoveSpeed; // action->Move.Speed;
							Physics_SetVelocity(entity->Rigidbody.Ptr, velocity);
						}

						return AI_PlayActionResult_Yield;
					}
				}
				break;
			}
		}
		break;

		case AIActionType_Interact:
		{
			Entity* interact = Entity_Get(action->Interact.Target);
			if (interact->Handle == ENTITY_NIL_HANDLE)
			{
				return AI_PlayActionResult_Failure;
			}

			Assert(interact->Type == EntityType_Interact && "Sanity Check");
			
			switch (interact->Data.Interact.Type)
			{
				case InteractType_Door:
				{
					Entity* door = Entity_Get(interact->Data.Interact.ParamsStatic[0].Entity);
					if (door->Handle == ENTITY_NIL_HANDLE)
					{
						return AI_PlayActionResult_Failure;
					}
					
					Assert(door->Type == EntityType_Door && "Sanity Check");

					bool shouldOpen = action->Interact.Params[0].Bool;

					while (door->Data.Door.IsOpen != shouldOpen)
					{
						door->Data.Door.ShouldChangeState = true;
						return AI_PlayActionResult_Yield;
					}

					return AI_PlayActionResult_Success;
				} break;

				default:
				{
					SDL_LogError(SDL_LOG_CATEGORY_ERROR, "AI_PlayAction(): Interact Type(%u) isn't implemented.", interact->Data.Interact.Type);
				}
				break;
			}
		}
		break;

		case AIActionType_TakeProp:
		{
			Entity* prop = Entity_Get(action->TakeProp.Prop);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				return AI_PlayActionResult_Failure;
			}

			Assert(prop->Type == EntityType_Prop && "Sanity Check");

			switch (plan->CurrentAction.State)
			{
				case 0: // Init
				{
					Transform pose = Entity_GetWorldPose(prop->Handle);

					Entity_Hierarchy_InsertAsLastChild(prop->Handle, entity->Handle);

					Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Kinematic);
					Physics_SetVelocity(prop->Rigidbody.Ptr, glm::vec3(0));

					f32 seconds = SDL_GetTicks() / 1000.0f;
					transientState->TakeProp.StartTime = seconds;
					transientState->TakeProp.StartPosition = pose.Position;
					transientState->TakeProp.StartRotation = pose.Rotation;
					plan->CurrentAction.State = 1;
					
					return AI_PlayActionResult_Yield;
				} break;

				case 1: // Animation Loop
				{
					f32 seconds = SDL_GetTicks() / 1000.0f;
					f32 t = (seconds - transientState->TakeProp.StartTime) / 2.0f;

					if (t < 1)
					{
						Physics_Teleport(prop->Rigidbody.Ptr,
							glm::mix(transientState->TakeProp.StartPosition, glm::vec3(entity->WorldTRS * glm::vec4(0, 1, -0.5f, 1)), t),
							glm::slerp(transientState->TakeProp.StartRotation, entity->Transform.Rotation, t)
						);

						return AI_PlayActionResult_Yield;
					}
					else
					{
						Physics_Teleport(prop->Rigidbody.Ptr,
							glm::vec3(entity->WorldTRS * glm::vec4(0, 1, -0.5f, 1)),
							entity->Transform.Rotation
						);
						
						Physics_Pause(prop->Rigidbody.Ptr);

						entity->HeldProp = prop->Handle;
						entity->MoveSpeed = ENTITY_MOVE_SPEED_SLOW;

						return AI_PlayActionResult_Success;
					}
				} break;

				default:
					return AI_PlayActionResult_Failure;
			}
		}
		break;

		case AIActionType_DropProp:
		{
			Entity* prop = Entity_Get(entity->HeldProp);
			if (prop->Handle == ENTITY_NIL_HANDLE)
			{
				Assert(false && "Sanity Check");
				return AI_PlayActionResult_Failure;
			}
			
			Assert(prop->Type == EntityType_Prop && "Sanity Check");

			Transform pose = Entity_GetWorldPose(prop->Handle);
			Entity_Hierarchy_InsertAsLastChild(prop->Handle, world->Root);

			Physics_Teleport(prop->Rigidbody.Ptr, pose.Position, pose.Rotation);
			Physics_ChangeRigidBodyType(prop->Rigidbody.Ptr, RigidbodyType_Dynamic);
			Physics_UnPause(prop->Rigidbody.Ptr);

			entity->HeldProp = ENTITY_NIL_HANDLE;
			entity->MoveSpeed = ENTITY_MOVE_SPEED_NORMAL;

			return AI_PlayActionResult_Success;
		}
		break;

		default:
		{
			SDL_LogError(SDL_LOG_CATEGORY_ERROR, "AI_PlayAction(): Action Type(%u) isn't implemented.", action->Type);
		}
		break;
	}

	return AI_PlayActionResult_Failure;
}

AI_TickPlanResult AI_TickPlan(EntityHandle entityHandle)
{
	Entity* entity = Entity_Get(entityHandle);

	AIPlan* plan = entity->AI.Plan;
	if (!plan)
	{
		return AI_TickPlanResult_NoPlan;
	}

	Assert(plan->ActionCount > 0 && "Sanity Check");

	AIAction* currentAction = &plan->Actions[plan->CurrentAction.Index];

	for (i32 i = 0; i < currentAction->PreconditionCount; i++)
	{
		AIFact* precondition = &currentAction->Preconditions[i];
		
		bool preconditionValid = AI_CheckPrecondition(precondition, entity);
		if (!preconditionValid)
		{
			return AI_TickPlanResult_FailedPrecondition;
		}
	}

	AI_PlayActionResult result = AI_PlayAction(currentAction, plan, entity);
	if (result == AI_PlayActionResult_Success)
	{
		u32 nextIndex = plan->CurrentAction.Index + 1;
		if (nextIndex < plan->ActionCount)
		{
			plan->CurrentAction = {};
			plan->CurrentAction.Index = nextIndex;
		}
		else
		{
			return AI_TickPlanResult_FinishedPlan; // Finished Plan
		}
	}
	
	return result == AI_PlayActionResult_Failure
		? AI_TickPlanResult_FailedAction
		: AI_TickPlanResult_Continue;
}