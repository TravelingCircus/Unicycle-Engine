#pragma once
#include "Common.h"
#include "Platform.h"

#include <glm.hpp>
#include <gtc/quaternion.hpp>

#pragma region Blackboard
#define BLACKBOARD_MAX_VARIABLES 8

typedef u8 BlackboardIndex;

#define BlackboardVariableType_VALUES()\
		X(Entity, 1, EntityHandle)	\
		X(Float,  2, f32		 )	\
		X(Int,	  3, i32		 )	\
		X(Bool,	  4, b32		 )	\

typedef u32 BlackboardVariableType;
enum BlackboardVariableType_
{
	BlackboardVariableType_Invalid = 0,

#define X(name, value, type) BlackboardVariableType_##name = value,
	BlackboardVariableType_VALUES()
#undef X

	BlackboardVariableType_COUNT_PLUS_ONE,
	BlackboardVariableType_COUNT = BlackboardVariableType_COUNT_PLUS_ONE-1,
};

union BlackboardVariableValue
{
#define X(name, value, type) type name;
	BlackboardVariableType_VALUES()
#undef X
};

struct TemplateBlackboardVariable
{
	String Name;
	BlackboardVariableType Type;
};

#pragma endregion

#define AI_NODE_ARENA_SIZE KiB(512)
#define AI_MAX_NODES_PER_TREE 128
#define AI_TREE_NAME_MAX_LENGTH 64

#define AI_NILL_NODE_INDEX 0
#define AI_ROOT_NODE_INDEX 1

typedef u16 AINodeIndex;

#define AINodeType_VALUES() \
	X(Selector, 2 ) \
	X(Sequence, 3 ) \
	X(Idle,		4 ) \
	X(Random,   5 ) \
	X(Interact,	6 ) \
	X(Move,		7 ) \
	X(Take,		8 ) \
	X(Drop,		9 ) \
	X(Find,		10) \

typedef u32 AINodeType;
enum AINodeType_
{
	AINodeType_Invalid = 0,
	AINodeType_Root = 1,
#define X(name, value) AINodeType_##name = value,
	AINodeType_VALUES()
#undef X
	AINodeType_COUNT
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

#define AINode_Random_MAX_OPTION_COUNT 8

struct AINode_Random
{
	// === Persistent ===
	BlackboardIndex Variable;
	u16 OptionCount;
	BlackboardVariableValue Options[AINode_Random_MAX_OPTION_COUNT];

	// === Transient ===
	u8 State;
	u8 LastIndex;
};

#define AINode_Move_DISTANCE_THRESHOLD 0.025f

struct AINode_Move
{
	// === Persistent ===
	f32 Speed;
	BlackboardIndex Target;
	
	// === Transient ===
	u8 State;
};

struct AINode_Interact
{
	// === Persistent ===
	BlackboardIndex Target;
	BlackboardVariableValue Params[INTERACT_PARAM_COUNT];
	BlackboardVariableType ParamTypes[INTERACT_PARAM_COUNT];
};

struct AINode_Take
{
	// === Persistent ===
	BlackboardIndex SourceVariable;

	// === Transient ===
	u8 State;
	f32 StartTime;
	glm::vec3 StartPosition;
	glm::quat StartRotation;
};

struct AINode_Drop
{

};

struct AINode_Find
{
	// === Persistent ===
	BlackboardIndex StoreVariable;

	EntityType EntityType;
	union
	{
		struct { PropType Type; } Prop;
	}Filters;
	f32 Range;
};

struct AINode
{
	AINodeType Type;
	
	bool Overridable;

	// NOTE(yarik): Tree local indices
	AINodeIndex Index;
	AINodeIndex Parent;
	AINodeIndex NextSibling;
	AINodeIndex PrevSibling;
	AINodeIndex FirstChild;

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

	BlackboardVariableValue Blackboard[BLACKBOARD_MAX_VARIABLES];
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

	TemplateBlackboardVariable Blackboard[BLACKBOARD_MAX_VARIABLES];
};

struct AI
{
	Pool* PlanPool;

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
String InteractType_ToString(InteractType type);

enum AIFactType
{
	AIFactType_Room_State,
	AIFactType_Room_Lighting,
	AIFactType_Entity_Position,
	AIFactType_Entity_Emotions,
	AIFactType_Entity_HasProp,
	// ... 
};

struct AIFact
{
	AIFactType Type;
	union
	{
		struct
		{

		} Room_State;
		
		struct
		{

		} Room_Lighting;

		struct
		{
			glm::vec3 Position;
			f32 DistanceThreshold;
		} Entity_Position;

		struct
		{

		} Entity_Emotions;

		struct
		{
			PropType PropType;
		} Entity_HasProp;

		// ...
	};
};

struct AIContradiction
{
	AIFact Wrong;
	AIFact Right;
};

struct AIWorldModel
{

};


enum AIActionType
{
	AIActionType_Idle,
	AIActionType_Move,
	AIActionType_Interact,
	AIActionType_TakeProp,
	AIActionType_DropProp,
};


#define AI_ACTION_MAX_PRECONDITIONS_COUNT 4
struct AIAction
{
	AIActionType Type;

	AIFact Preconditions[AI_ACTION_MAX_PRECONDITIONS_COUNT];
	u64 PreconditionCount;

	// TODO(yarik): Add Postconditions

	union
	{
		struct
		{
			f32 Duration;
		} Idle;

		struct
		{
			glm::vec3 TargetPosition;
		} Move;

		struct
		{
			EntityHandle Target;
			BlackboardVariableValue Params[INTERACT_PARAM_COUNT];
		} Interact;

		struct
		{
			EntityHandle Prop;
		} TakeProp;
	};
};

union AIActionTransientState
{
	struct
	{
		f32 EnterTime;
	} Idle;

	struct
	{

	} Interact;

	struct
	{
		f32 StartTime;
		glm::vec3 StartPosition;
		glm::quat StartRotation;
	} TakeProp;
};

#define AI_PLAN_MAX_ACTION_COUNT 10
struct AIPlan
{
	AIAction Actions[AI_PLAN_MAX_ACTION_COUNT];
	u32 ActionCount;
	
	struct
	{
		u16 Index;
		u16 State;
		AIActionTransientState Transient;
	} CurrentAction;
};

enum AIGoalType
{

};

struct AIGoal
{
	AIGoalType Type;
};

enum MotivationType
{
	MotivationType_StayAlive,
	MotivationType_PerformJob,
	// ...
};

struct Motivation
{
	MotivationType Type;

	u32 Priority;

	union
	{
		struct
		{

		} StayAlive;

		struct
		{

		} PerformJob;

		// ...
	};
};

AIAction* AI_CollectAvailableActions(EntityHandle entityHandle, Arena* arena, u32* outActionCount);
String AI_PreparePrompt(EntityHandle entityHandle, /*WorldModel,*/ AIAction* availableActions, u32 actionsCount /*, Motivation*/);

// NOTE(yarik): Devised plan is set to Entity's Plan
bool AI_Planner_DevisePlanFor(EntityHandle entityHandle);

enum AI_TickPlanResult
{
	AI_TickPlanResult_NoPlan,
	AI_TickPlanResult_FailedPrecondition,
	AI_TickPlanResult_FailedAction,
	AI_TickPlanResult_Continue,
	AI_TickPlanResult_FinishedPlan,
};

AI_TickPlanResult AI_TickPlan(EntityHandle entityHandle);