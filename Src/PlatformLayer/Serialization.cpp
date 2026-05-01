#include "Serialization.h"

struct SerializedLine
{
	String Label;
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

static NumberToHexFlags s_NumToHexFlags = NumberToHexFlags_PrependPrefix | NumberToHexFlags_CapitalHexes;

SerializedLine* Serialization_AppendLine(SerializationState* state, const char* label, String value, String comment)
{
	SerializedLine* line = (SerializedLine*)Memory::Arena_Alloc(state->Arena, sizeof(SerializedLine));
	line->Label = Str_Copy(Str_FromCStr(label), state->Arena);
	line->Content = value;
	line->Comment = comment;

	if (state->FirstLine == nullptr)
	{
		state->FirstLine = line;
		state->LastLine = line;
	}
	else
	{
		state->LastLine->Next = line;
		state->LastLine = line;
	}

	return line;
}

SerializedLine* Serialization_AppendU64(SerializationState* state, const char* label, u64 value)
{
	// Content: "hex"
	String content = Str_FromU64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "uint"
	String comment = Str_FromU64(value, state->Arena);

	return Serialization_AppendLine(state, label, content, comment);
}

SerializedLine* Serialization_AppendI64(SerializationState* state, const char* label, i64 value)
{
	// Content: "hex"
	String content = Str_FromI64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "int"
	String comment = Str_FromI64(value, state->Arena);

	return Serialization_AppendLine(state, label, content, comment);
}

SerializedLine* Serialization_AppendF32(SerializationState* state, const char* label, f32 value)
{
	// Content: "hex"
	String content = Str_FromF32ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "float"
	String comment = Str_FromF32(value, 6, state->Arena);

	return Serialization_AppendLine(state, label, content, comment);
}

SerializedLine* Serialization_AppendF64(SerializationState* state, const char* label, f64 value)
{
	// Content: "hex"
	String content = Str_FromF64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "double"
	String comment = Str_FromF64(value, 6, state->Arena);

	return Serialization_AppendLine(state, label, content, comment);
}

SerializedLine* Serialization_AppendBool(SerializationState* state, const char* label, bool value)
{
	// Content: "true/false"
	String content = value
		? Str_Copy(Str("true", 4), state->Arena)
		: Str_Copy(Str("false", 5), state->Arena);

	// Comment: Empty
	String comment = String{};

	return Serialization_AppendLine(state, label, content, comment);
}

SerializedLine* Serialization_AppendString(SerializationState* state, const char* label, String value)
{
	// Content: "String"
	String content = Str_Copy(value, state->Arena);

	// Comment: Empty
	String comment = String{};

	return Serialization_AppendLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* Serialization_AppendVector3(SerializationState* state, const char* label, glm::vec3 value)
{
	// Content: "[ hex hex hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	content.Size += Str_FromF32ToHex(value.z, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; u8* contentEnding = Memory::Arena_Alloc(state->Arena, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	comment.Size += Str_FromF32(value.z, 6, state->Arena).Size;
	comment.Size += 2; u8* commentEnding = Memory::Arena_Alloc(state->Arena, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return Serialization_AppendLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* Serialization_AppendQuaternion(SerializationState* state, const char* label, glm::quat value)
{	
	// Content: "[ hex hex hex hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	content.Size += Str_FromF32ToHex(value.z, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	content.Size += Str_FromF32ToHex(value.w, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; u8* contentEnding = Memory::Arena_Alloc(state->Arena, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float float ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	comment.Size += Str_FromF32(value.z, 6, state->Arena).Size;
	comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	comment.Size += Str_FromF32(value.w, 6, state->Arena).Size;
	comment.Size += 2; u8* commentEnding = Memory::Arena_Alloc(state->Arena, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return Serialization_AppendLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* Serialization_AppendU32Array(SerializationState* state, const char* label, u32* array, u64 arraySize)
{	
	// Content: "[ hex ... hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	for (i32 i = 0; i < arraySize; i++)
	{
		content.Size += Str_FromU64ToHex(array[i], s_NumToHexFlags, state->Arena).Size;
		content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	}
	content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ']';

	// Comment: "[ u32 ... u32 ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	for (i32 i = 0; i < arraySize; i++)
	{
		comment.Size += Str_FromU64(array[i], state->Arena).Size;
		comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	}
	comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ']';

	return Serialization_AppendLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
String Serialization_Bake(SerializationState* state)
{
	String result = String{};
	for (SerializedLine* line = state->FirstLine;
		line != nullptr;
		line = line->Next)
	{
		result = Str_Concat(result, line->Label, state->Arena);
		result = Str_Concat(result, Str(" : ", 3), state->Arena);
		result = Str_Concat(result, line->Content, state->Arena);
		
		if (line->Comment.Size > 0)
		{
			result = Str_Concat(result, Str(" | ", 3), state->Arena);
			result = Str_Concat(result, line->Comment, state->Arena);
		}

		result = Str_Concat(result, Str("\r\n", 2), state->Arena);
	}

	return result;
}

String SerializeEntity(EntityHandle entityHandle, Memory::Arena* arena)
{
	Entity* entity = Entity_Get(entityHandle);

	SerializationState state = SerializationState{};
	state.Arena = arena;
	
	Serialization_AppendLine(&state, "VERSION", Str_FromU64(ENTITY_VERSION, state.Arena), String{});
	Serialization_AppendLine(&state, "TYPE", Str_FromU64ToHex(entity->Type, s_NumToHexFlags, state.Arena), EntityType_ToString(entity->Type));
	Serialization_AppendU64(&state, "HANDLE", entity->Handle);
	Serialization_AppendString(&state, "NAME", entity->Name);
	Serialization_AppendBool(&state, "ENABLED", entity->Enabled);
	Serialization_AppendLine(&state, "FLAGS", Str_FromU64ToHex(entity->Flags, s_NumToHexFlags, state.Arena), String{});
	Serialization_AppendU64(&state, "PARENT", entity->Parent);
	Serialization_AppendU64(&state, "FIRST_CHILD", entity->FirstChild);
	Serialization_AppendU64(&state, "PREV_SIBLING", entity->PrevSibling);
	Serialization_AppendU64(&state, "NEXT_SIBLING", entity->NextSibling);
	Serialization_AppendVector3(&state, "TRANSFORM_POSITION", entity->Transform.Position);
	Serialization_AppendQuaternion(&state, "TRANSFORM_ROTATION", entity->Transform.Rotation);
	Serialization_AppendVector3(&state, "TRANSFORM_SCALE", entity->Transform.Scale);
	// "WORLD_TRS || SKIP"
	Serialization_AppendU64(&state, "MODEL_ID", entity->ModelId);
	Serialization_AppendU64(&state, "MATERIALS_COUNT", entity->MaterialsCount);
	Serialization_AppendU32Array(&state, "MATERIALS_IDS", entity->MaterialsIds, entity->MaterialsCount);
	// "RIGIDBODY || SKIP"
	Serialization_AppendBool(&state, "AI_IS_ACTIVE", entity->AI.IsActive);
	Serialization_AppendU64(&state, "AI_BEHAVIOUR_TREE_TEMPLATE_ID", entity->AI.BehaviourTree.TemplateId);
	// "AI_WAYPOINTS || SKIP, MOVE SOMEWHERE"
	Serialization_AppendU64(&state, "AI_CURRENT_WAYPOINT", entity->AI.CurrentWaypoint);
	// "AI_WAYPOINTS_COUNT || SKIP, MOVE SOMEWHERE"
	Serialization_AppendBool(&state, "INFESTED", entity->Infested);
	// "CONTROLLING_SOMEONE || SKIP, MOVE SOMEWHERE"
	Serialization_AppendBool(&state, "ALIVE", entity->Alive);

	String result = Serialization_Bake(&state);
	return result;
}