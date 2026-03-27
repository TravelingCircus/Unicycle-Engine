#pragma once
#include<Common.h>

typedef u64 AINodeIndex;

#define AINodeType_VALUES() \
	X(Invalid,	0) \
	X(Selector, 1) \
	X(Sequence, 2) \
	X(Idle,		3) \
	X(Wander,	4) \

enum AINodeType
{
#define X(name, value) AINodeType_##name = value,
	AINodeType_VALUES()
#undef X
};

// NOTE(yarik): struct forward declarations
#define X(name, value) struct AINode_##name;
AINodeType_VALUES()
#undef X

struct AINode;

struct AINode_Invalid
{

};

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

struct AINode_Wander
{
	i32 TargetWaypoint;
	f32 Speed;
};

struct AINode
{
	AINodeType Type;
	
	// NOTE(yarik): Tree local indices
	AINodeIndex Index;
	AINodeIndex ParentIndex;
	AINodeIndex NextSibling;
	AINodeIndex PrevSibling;
	AINodeIndex FirstChild;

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
	EntityId EntityId;
	u64 RootIndexOffset; // NOTE(yarik): Offset of Tree root node index in global AINode array
	
	// NOTE(yarik): Should be cleared on tree reset
	// NOTE(yarik): Tree local index
	AINodeIndex CurrentIndex;
	AINodeIndex LastEvaluatedIndex;
	AINodeResult LastEvaluatedResult;
};

//TODO(yarik): Add AI_InstantiateBehaviourTree();
//TODO(yarik): Add AI_InstantiateBehaviourTreeInPlace();
AITreeResult AI_EvaluateTree(BehaviourTree* tree);