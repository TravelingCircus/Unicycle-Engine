#include "Serialization.h"

enum FieldType
{
	INT,
	FLOAT,
	BOOL,
	INT_ARRAY,
	FLOAT_ARRAY,
	VECTOR_3,
	QUATERNION,
	STRING
};

struct SerializedLine
{
	SerializedLine* Next;
	String Line;
};

SerializedLine SerializeField(const char* fieldName, void* fieldValue, FieldType fieldType, Memory::Arena* arena)
{
	return SerializedLine{};
}

String SerializeEntity(Entity* entity, Memory::Arena* arena)
{
	SerializedLine firstLine = SerializedLine{};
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