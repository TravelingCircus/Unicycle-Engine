#include "Serialization.h"

struct SerializedLine
{
	String Lable;
	String Content;
	String Comment;
	SerializedLine* Next;
};

struct SerializationState
{
	SerializedLine* FirstLine;
	SerializedLine* LastLine;
	Memory::Arena* Arena;
};

String SerializeEntity(Entity* entity, Memory::Arena* arena)
{
	
	// "VERSION : int"
	// "TYPE : int | String"
	// "HANDLE : hex | int || REPLACE WITH ID"
	// "NAME : String"
	// "ENABLED : bool"
	// "FLAGS : hex"
	// "PARENT : hex"
	// "FIRST_CHILD : hex"
	// "NEXT_SIBLING : hex"
	// "PREV_SIBLING : hex"
	// "TRANSFORM_POSITION : [hex hex hex] | [float float float]"
	// "TRANSFORM_ROTATION : [hex hex hex hex] | [float float float float]"
	// "TRANSFORM_SCALE : [hex hex hex] | [float float float]"
	// "WORLD_TRS || SKIP"
	// "MODEL_ID : int"
	// "MATERIALS_COUNT : int"
	// "MATERIALS_IDS : [int ... int]"
	// "RIGIDBODY || SKIP"
	// "AI_IS_ACTIVE : bool"
	// "AI_BEHAVIOUR_TREE_TEMPLATE_ID : int"
	// "AI_WAYPOINT || SKIP, MOVE SOMEWHERE"
	// "AI_CURRENT_WAYPOINT : int"
	// "AI_WAYPOINTS_COUNT || SKIP, MOVE SOMEWHERE"
	// "INFESTED : bool"
	// "CONTROLLING_SOMEONE || SKIP, MOVE SOMEWHERE"
	// "ALIVE : bool"

	return String{};
}

Entity DeserializeEntity(UniIO::Path filePath)
{
	return Entity{};
}