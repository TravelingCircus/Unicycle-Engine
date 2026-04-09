#pragma once
#include "Common.h"
#include "Platform.h"
#include <glm.hpp>

#define AI_NODE_ARENA_SIZE KiB(512)
#define AI_MAX_NODES_PER_TREE 128
#define AI_TREE_NAME_MAX_LENGTH 64

#define AI_NILL_NODE_INDEX 0
#define AI_ROOT_NODE_INDEX 1

typedef u64 AINodeIndex;

#define AINodeType_VALUES() \
	X(Selector, 2) \
	X(Sequence, 3) \
	X(Idle,		4) \
	X(Wander,	5) \

enum AINodeType
{
	AINodeType_Invalid = 0,
	AINodeType_Root = 1,
#define X(name, value) AINodeType_##name = value,
	AINodeType_VALUES()
#undef X
};

// NOTE(yarik): struct forward declarations
#define X(name, value) struct AINode_##name;
AINodeType_VALUES()
#undef X

struct AINode;

struct AINode_Invalid;
struct AINode_Root;

struct AINode_Selector
{
	AINodeIndex ActiveChildIndex; // NOTE(yarik): Tree local index
};

struct AINode_Sequence
{
	AINodeIndex ActiveChildIndex; // NOTE(yarik): Tree local index
};

struct AINode_Idle
{
	f32 EnterTime;
	f32 IdleDuration;
};

#define AINode_Wander_MAX_PATH_COUNT 64

struct AINode_Wander
{
	bool WaypointUpdated;
	i32 TargetWaypoint;
	f32 DistanceThreshold;
	f32 Speed;

	glm::vec3 Path[AINode_Wander_MAX_PATH_COUNT];
	i32 PathCount;
	
	i32 CurrentPathPoint;
};

struct AINode
{
	AINodeType Type;
	
	// NOTE(yarik): Tree local indices
	AINodeIndex Index;
	AINodeIndex Parent;
	AINodeIndex NextSibling;
	AINodeIndex PrevSibling;
	AINodeIndex FirstChild;
	
	f32 EditorNodePosition[2]; //FIXME(nashik): Ideally, this wouldn't be here

	union
	{
#define X(name, value) AINode_##name name;
		AINodeType_VALUES()
#undef X
	};
};

enum AINodeResult
{
	AINodeResult_Ok,
	AINodeResult_Failed,
	AINodeResult_Continue,
	AINodeResult_Yield,
};

enum AITreeResult
{
	AITreeResult_ResetTree,
	AITreeResult_Yield,
};

struct BehaviourTree
{
	u64 TemplateId;
	u64 NodeCount;

	u64 RootIndexOffset; // NOTE(yarik): Offset of Tree root node index in global AINode array
	
	// NOTE(yarik): Should be cleared on tree reset
	// NOTE(yarik): Tree local index
	AINodeIndex CurrentIndex;
	AINodeIndex LastEvaluatedIndex;
	AINodeResult LastEvaluatedResult;
};

struct BehaviourTreeTemplate
{
	u64 Id;
	String Name;
	BehaviourTreeTemplate* Next;

	u64 NodeCount;
	AINode Nodes[AI_MAX_NODES_PER_TREE];
	
	AINodeIndex LastNodeIndex; // NOTE(yarik): Index of last added node. Needed to copy a tree with holes in node array
};

struct AI
{
	Memory::Arena* BehaviourTreeArena;
	AINode* NodeArray; //Note(nashik): a typed view into the BT Arena

	BehaviourTreeTemplate* TemplateList;
};


void AI_Init(GameMemory* gameMemory);

BehaviourTree AI_Tree_Instantiate(BehaviourTreeTemplate* treeTemplate);
void AI_Tree_Reset(BehaviourTree* tree);
AITreeResult AI_Tree_Evaluate(EntityId entityId, BehaviourTree* tree);

BehaviourTreeTemplate* AI_TreeTemplate_Create();
AINode* AI_TreeTemplate_AddNode(BehaviourTreeTemplate* treeTemplate, AINodeType nodeType);
void AI_TreeTemplate_RemoveNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex nodeIndex);
bool AI_TreeTemplate_CanParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child);
void AI_TreeTemplate_ParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child);
void AI_TreeTemplate_UnParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex nodeIndex);

String AI_NodeType_ToString(AINodeType nodeType);

//TODO
// [X] Add NILL value for Node array
// [X] Add Root Node Type
// [X] Instantiate new template version and point to it
// [X] Template node removal
// [ ] Later: reindex on save