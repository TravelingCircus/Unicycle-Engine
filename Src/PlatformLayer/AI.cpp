#include "AI.h"
#include "Entity.h"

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
	
	AINode* current = AINodes[tree->RootIndexOffset + tree->CurrentIndex];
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
					AINode* activeChild = &AINodes[tree->RootIndexOffset + current->Selector.ActiveChildIndex];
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
					AINode* activeChild = &AINodes[tree->RootIndexOffset + current->Selector.ActiveChildIndex];
					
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

#undef RETURN_OK
#undef RETURN_FAILED
#undef RETURN_CONTINUE
#undef RETURN_YIELD
}

AITreeResult AI_EvaluateTree(BehaviourTree* tree)
{
	Entity* entity = Entity_Get(tree->EntityId);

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