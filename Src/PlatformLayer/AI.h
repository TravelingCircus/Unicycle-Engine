#pragma once
#include "Common.h"
#include "Platform.h"
#include <glm.hpp>

#define AI_NODE_ARENA_SIZE KiB(512)
#define AI_MAX_NODES_PER_TREE 128
#define AI_TREE_NAME_MAX_LENGTH 64

#define AI_NILL_NODE_INDEX 0
#define AI_ROOT_NODE_INDEX 1

typedef u32 AINodeIndex;

#define AINodeType_VALUES() \
	X(Selector, 2) \
	X(Sequence, 3) \
	X(Idle,		4) \
	X(Wander,	5) \

typedef u32 AINodeType;
enum AINodeType_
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
	// === Persistent ===
	// === Transient ===
	AINodeIndex ActiveChildIndex; // NOTE(yarik): Tree local index
};

struct AINode_Sequence
{
	// === Persistent ===
	// === Transient ===
	AINodeIndex ActiveChildIndex; // NOTE(yarik): Tree local index
};

struct AINode_Idle
{
	// === Persistent ===
	f32 Duration;

	// === Transient ===
	f32 EnterTime;
};

#define AINode_Wander_MAX_WAYPOINT_COUNT 16
#define AINode_Wander_DISTANCE_THRESHOLD 0.025f

struct AINode_Wander
{
	// === Persistent ===
	f32 Speed;

	i32 WaypointCount;
	EntityHandle Waypoints[AINode_Wander_MAX_WAYPOINT_COUNT];

	// === Transient ===
	bool WaypointUpdated;
	i32 TargetWaypoint;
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

	bool Overridable;
	glm::vec2 EditorPosition;

	union
	{
#define X(name, value) AINode_##name name;
		AINodeType_VALUES()
#undef X
	} Data;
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

// WISDOM(yarik): Behaviour Trees
//
// -	The behaviour trees are implemented as sparce arrays of AI nodes.
// 
// -	The size of the array is fixed for templates, but can vary for instances.
// 
// -	When instantiating an instance, only the required occupied subrange (still sparce) of the template tree is copied.
// 
// -	For ease of copying, individual nodes are referenced by their local indices within the node array of the tree.

struct BehaviourTree
{
	u64 TemplateId;
	u64 FurthermostNodeIndex;

	u64 NodeArrayBaseIndex; // NOTE(yarik): Offset of Tree first node index in global AI node array
	
	// NOTE(yarik): All fields below should be cleared on tree reset
	AINodeIndex CurrentIndex;
	AINodeIndex LastEvaluatedIndex;
	AINodeResult LastEvaluatedResult;
};

struct BehaviourTreeTemplate
{
	u64 Id;
	String Name;
	
	BehaviourTreeTemplate* Next; // For the global template list
	
	bool IsDirty;

	AINodeIndex FurthermostNodeIndex;
	u64 NodeCount;
	AINode Nodes[AI_MAX_NODES_PER_TREE];
};

struct AI
{
	Arena* BehaviourTreeArena;
	AINode* NodeArray; // NOTE(nashik): a typed view into the BT Arena

	BehaviourTreeTemplate* TemplateList;
};


void AI_Init(GameMemory* gameMemory);

void AI_NodeOverrides_RemoveHolesAndInvalidNodes(EntityHandle entityHandle, BehaviourTreeTemplate* treeTemplate, Arena* arena);

BehaviourTree AI_Tree_Instantiate(BehaviourTreeTemplate* treeTemplate, AINode* nodeOverrides, u32 nodeOverridesCount);
void AI_Tree_Reset(BehaviourTree* tree, AINode* nodeOverrides, u32 nodeOverridesCount);
AITreeResult AI_Tree_Evaluate(EntityHandle entityHandle, BehaviourTree* tree);

BehaviourTreeTemplate* AI_TreeTemplate_Create();
AINode* AI_TreeTemplate_AddNode(BehaviourTreeTemplate* treeTemplate, AINodeType nodeType);
void AI_TreeTemplate_RemoveNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex nodeIndex);
bool AI_TreeTemplate_CanParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child);
void AI_TreeTemplate_ParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex parent, AINodeIndex child);
void AI_TreeTemplate_UnParentNode(BehaviourTreeTemplate* treeTemplate, AINodeIndex nodeIndex);
bool AI_TreeTemplate_Save(BehaviourTreeTemplate* treeTemplate);

String AINodeType_ToString(AINodeType nodeType);