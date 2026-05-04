#include "Serialization.h"
#include <SDL3/SDL_Log.h>
#include <Platform.h>

extern GameMemory _gameMemory;

#pragma region Serialization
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
	*line = SerializedLine{};
	line->Label = Str_Copy(Str_FromCStr(label), state->Arena);
	line->Content = value;
	line->Comment = comment;
	line->Next = nullptr;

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
SerializedLine* Serialization_AppendVector2(SerializationState* state, const char* label, glm::vec2 value)
{
	// Content: "[ hex hex hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; u8* contentEnding = Memory::Arena_Alloc(state->Arena, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; Memory::Arena_Alloc(state->Arena, 1)[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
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
#pragma endregion

#pragma region Deserialization
struct DeserializationState
{
	String Serialized;
	u32 NextLineOffset;
	Memory::Arena* Arena;
};

SerializedLine ReadLine(DeserializationState* state)
{
	// Line: "LABEL : CONTENT | COMMENT\r\n"	
	char* labelStart = &state->Serialized.Chars[state->NextLineOffset];
	u32 labelSize = 0;

	char* contentStart = nullptr;
	u32 contentSize = 0;

	char* commentStart = nullptr;
	u32 commentSize = 0;

	u32 labelContentDelimeterIndex = 0;
	u32 contentCommentDelimeterIndex = 0;
	for (u32 i = state->NextLineOffset; i < state->Serialized.Size; i++)
	{
		char character = state->Serialized.Chars[i];
		
		if (character == '\n') // Unix/Linux LF
		{
			state->NextLineOffset = i + 1;
			break;
		}
		else if (character == '\r') // Windows CRLF
		{
			char nextCharacter = state->Serialized.Chars[i+1];
			Assert(nextCharacter == '\n' && "Invalid line ending. Should be LF or CRLF");
			
			state->NextLineOffset = i + 2;
			break;
		}
		else if (character == ':')
		{
			labelContentDelimeterIndex = i;
		}
		else if (character == '|')
		{
			contentCommentDelimeterIndex = i;
		}
		else
		{
			if (labelContentDelimeterIndex == 0) // Process Label
			{
				if (character != ' ')
				{
					labelSize++;
				}
			}
			else
			{
				if (contentCommentDelimeterIndex == 0) // Process Content
				{
					// " hex|"
					// ...
					// " hex |"
					// " [ hex ... hex ]|"
					// ...
					// " [ hex ... hex ] |"

					if (contentStart == nullptr) // Searching for first character of Content
					{
						if (character != ' ')
						{
							contentStart = &state->Serialized.Chars[i];
							contentSize = 1;
						}
					}
					else
					{
						contentSize++;
					}
				}
				else // Process Comment
				{
					// " num|"
					// ...
					// " num |"
					// " [ num ... num ]|"
					// ...
					// " [ num ... num ] |"

					if (commentStart == nullptr) // Searching for first character of Comment
					{
						if (character != ' ')
						{
							commentStart = &state->Serialized.Chars[i];
							commentSize = 1;
						}
					}
					else
					{
						commentSize++;
					}
				}
			}
		}
	}

	Assert(labelStart != nullptr && labelSize > 0 && "Parsing invalid serialized line");
	Assert(contentStart != nullptr && contentSize > 0 && "Parsing invalid serialized line");

	// Trim spaces from end of the Content
	for (i32 i = contentSize - 1; i >= 0; i--)
	{
		char character = contentStart[i];
		if (character == ' ')
		{
			contentSize--;
		}
		else
		{
			break;
		}
	}

	// Trim spaces from end of the Comment
	if (commentSize > 0)
	{
		for (i32 i = commentSize-1; i >= 0; i--)
		{
			char character = contentStart[i];
			if (character == ' ')
			{
				commentSize--;
			}
			else
			{
				break;
			}
		}
	}

	SerializedLine line = SerializedLine{};
	line.Label = Str(labelStart, labelSize);
	line.Content = Str(contentStart, contentSize);
	line.Comment = commentSize > 0 ? Str(commentStart, commentSize) : String{};
	return line;
}

u64 ReadU64Line(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToU64FromHex(line.Content);
}

i64 ReadI64Line(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToI64FromHex(line.Content);
}

f32 ReadF32Line(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToF32FromHex(line.Content);
}

f64 ReadF64Line(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToF64FromHex(line.Content);
}

bool ReadBoolLine(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	bool value = false;
	if (Str_Compare(line.Content, Str_FromCStr("true")) == 0)
	{
		value = true;
	}
	else if (Str_Compare(line.Content, Str_FromCStr("false")) == 0)
	{
		value = false;
	}
	else
	{
		SDL_Log("Bool value is invalid at %llu position", state->NextLineOffset);
		value = false;
	}

	return value;
}

String ReadStringLine(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return line.Content;
}

glm::vec3 ReadVector3Line(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);
	
	// Vector3 Line Content: "[ hex hex hex ]"
	glm::vec3 value = glm::vec3(0.0f, 0.0f, 0.0f);
	f32* valueAsF32Array = (f32*)&value;

	u32 vectorElementIndex = 0;
	String vectorElement = String{};
	bool parsingVectorElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Chars[i];
		
		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingVectorElement)
			{
				parsingVectorElement = false;

				valueAsF32Array[vectorElementIndex++] = Str_ToF32FromHex(vectorElement);
				vectorElement = String{};
			}
		}
		else
		{
			if (!parsingVectorElement)
			{
				parsingVectorElement = true;

				vectorElement = Str(&line.Content.Chars[i], 1);
			}
			else
			{
				vectorElement.Size++;
			}
		}
	}

	return value;
}

glm::vec2 ReadVector2Line(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	// Vector2 Line Content: "[ hex hex ]"
	glm::vec2 value = glm::vec2(0.0f, 0.0f);
	f32* valueAsF32Array = (f32*)&value;

	u32 vectorElementIndex = 0;
	String vectorElement = String{};
	bool parsingVectorElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Chars[i];

		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingVectorElement)
			{
				parsingVectorElement = false;

				valueAsF32Array[vectorElementIndex++] = Str_ToF32FromHex(vectorElement);
				vectorElement = String{};
			}
		}
		else
		{
			if (!parsingVectorElement)
			{
				parsingVectorElement = true;

				vectorElement = Str(&line.Content.Chars[i], 1);
			}
			else
			{
				vectorElement.Size++;
			}
		}
	}

	return value;
}

glm::quat ReadQuaternionLine(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	// Quaternion Line Content: "[ hex hex hex hex ]"
	glm::quat value = glm::quat(0.0f, 0.0f, 0.0f, 0.0f);
	f32* valueAsF32Array = (f32*)&value;

	u32 vectorElementIndex = 0;
	String vectorElement = String{};
	bool parsingVectorElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Chars[i];

		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingVectorElement)
			{
				parsingVectorElement = false;

				valueAsF32Array[vectorElementIndex++] = Str_ToF32FromHex(vectorElement);
				vectorElement = String{};
			}
		}
		else
		{
			if (!parsingVectorElement)
			{
				parsingVectorElement = true;

				vectorElement = Str(&line.Content.Chars[i], 1);
			}
			else
			{
				vectorElement.Size++;
			}
		}
	}

	return value;
}

void ReadU32ArrayLine(DeserializationState* state, const char* expectedLabel, u32* array, u32 elementCount)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);
	
	//Array Line Content: "[ hex ... hex ]"
	u32 arrayElementIndex = 0;
	String arrayElement = String{};
	bool parsingArrayElement = false;

	for (i32 i = 0; i < line.Content.Size; i++)
	{
		char character = line.Content.Chars[i];

		if (character == '[')
		{
			// Skip
		}
		else if (character == ' ' || character == ',' || character == ']')
		{
			if (parsingArrayElement)
			{
				parsingArrayElement = false;

				array[arrayElementIndex++] = (u32)Str_ToU64FromHex(arrayElement);
				arrayElement = String{};
			}
		}
		else
		{
			if (!parsingArrayElement)
			{
				parsingArrayElement = true;

				arrayElement = Str(&line.Content.Chars[i], 1);
			}
			else
			{
				arrayElement.Size++;
			}
		}
	}
}
#pragma endregion

#pragma region Entity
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

Entity DeserializeEntity(String serializedEntity, Memory::Arena* arena)
{
	DeserializationState state{};
	state.Serialized = serializedEntity;
	state.NextLineOffset = 0;
	state.Arena = arena;

	String version = ReadStringLine(&state, "VERSION");
	if (Str_ToU64(version) != ENTITY_VERSION)
	{
		SDL_Log("Serialized entity version doesn't match up with actual version");
		return *Entity_Get(ENTITY_NIL_HANDLE);
	}

	Entity entity = Entity{};
	entity.Type = (EntityType)ReadU64Line(&state, "TYPE");
	entity.Handle = ReadU64Line(&state, "HANDLE");
	entity.Name = Str_Copy(ReadStringLine(&state, "NAME"), arena); //TODO(yarik): Copy to permanent arena
	entity.Enabled = ReadBoolLine(&state, "ENABLED");
	entity.Flags = (EntityFlags)ReadU64Line(&state, "FLAGS");
	entity.Parent = ReadU64Line(&state, "PARENT");
	entity.FirstChild = ReadU64Line(&state, "FIRST_CHILD");
	entity.PrevSibling = ReadU64Line(&state, "PREV_SIBLING");
	entity.NextSibling = ReadU64Line(&state, "NEXT_SIBLING");
	entity.Transform = Transform{};
	entity.Transform.Position = ReadVector3Line(&state, "TRANSFORM_POSITION");
	entity.Transform.Rotation = ReadQuaternionLine(&state, "TRANSFORM_ROTATION");
	entity.Transform.Scale = ReadVector3Line(&state, "TRANSFORM_SCALE");
	// "WORLD_TRS || SKIP"
	entity.ModelId = ReadU64Line(&state, "MODEL_ID");
	
	entity.MaterialsCount = ReadU64Line(&state, "MATERIALS_COUNT");
	ReadU32ArrayLine(&state, "MATERIALS_IDS", entity.MaterialsIds, entity.MaterialsCount);
	
	// "RIGIDBODY || SKIP"
	entity.AI = {};
	entity.AI.IsActive = ReadBoolLine(&state, "AI_IS_ACTIVE");
	entity.AI.BehaviourTree = BehaviourTree{};
	entity.AI.BehaviourTree.TemplateId = ReadU64Line(&state, "AI_BEHAVIOUR_TREE_TEMPLATE_ID");	
	// "AI_WAYPOINTS || SKIP, MOVE SOMEWHERE"
	entity.AI.CurrentWaypoint = ReadU64Line(&state, "AI_CURRENT_WAYPOINT");
	// "AI_WAYPOINTS_COUNT || SKIP, MOVE SOMEWHERE"
	entity.Infested = ReadBoolLine(&state, "INFESTED");
	// "CONTROLLING_SOMEONE || SKIP, MOVE SOMEWHERE"
	entity.Alive = ReadBoolLine(&state, "ALIVE");

	return entity;
}
#pragma endregion

#pragma region BehaviourTree
String SerializeBehaviourTreeTemplate(BehaviourTreeTemplate* treeTemplate, Memory::Arena* arena)
{
	SerializationState state = SerializationState{};
	state.Arena = _gameMemory.FrameArena;

	Serialization_AppendU64(&state, "ID", treeTemplate->Id);
	Serialization_AppendString(&state, "NAME", treeTemplate->Name);
	
	Serialization_AppendU64(&state, "FURTHERMOST_NODE_INDEX", treeTemplate->FurthermostNodeIndex);
	Serialization_AppendU64(&state, "NODE_COUNT", treeTemplate->NodeCount-1);

	for (u32 i = 0; i <= treeTemplate->FurthermostNodeIndex; i++)
	{
		AINode* node = &treeTemplate->Nodes[i];
		if (node->Type == AINodeType_Invalid) continue;

		Serialization_AppendLine(&state, "TYPE", Str_FromU64ToHex(node->Type, s_NumToHexFlags, state.Arena), AINodeType_ToString(node->Type));
		Serialization_AppendU64(&state, "INDEX", node->Index);
		Serialization_AppendU64(&state, "PARENT", node->Parent);
		Serialization_AppendU64(&state, "NEXT_SIBLING", node->NextSibling);
		Serialization_AppendU64(&state, "PREV_SIBLING", node->PrevSibling);
		Serialization_AppendU64(&state, "FIRST_CHILD", node->FirstChild);
		Serialization_AppendVector2(&state, "EDITOR_POSITION", node->EditorPosition);
		
		switch (node->Type)
		{
		case AINodeType_Root:
		case AINodeType_Selector:
		case AINodeType_Sequence:
			break;
		case AINodeType_Idle:
			Serialization_AppendF32(&state, "IDLE_DURATION", node->Idle.Duration);
			break;
		case AINodeType_Wander:
			Serialization_AppendF32(&state, "WANDER_SPEED", node->Wander.Speed);
			break;
		}
	}

	return Str_Copy(Serialization_Bake(&state), arena);
}

bool DeserializeBehaviourTreeTemplate(String serialized, BehaviourTreeTemplate* allocatedTemplate)
{
	DeserializationState state{};
	state.Serialized = serialized;
	state.NextLineOffset = 0;
	state.Arena = _gameMemory.FrameArena;

	allocatedTemplate->Id = ReadU64Line(&state, "ID");
	allocatedTemplate->Name = Str_Copy(ReadStringLine(&state, "NAME"), _gameMemory.PermanentArena);

	allocatedTemplate->FurthermostNodeIndex = ReadU64Line(&state, "FURTHERMOST_NODE_INDEX");
	u32 serializedNodeCount = ReadU64Line(&state, "NODE_COUNT");
	allocatedTemplate->NodeCount = serializedNodeCount+1; // To account for the nil node

	AINode node = AINode{};
	for (u32 i = 0; i < serializedNodeCount; i++)
	{
		node.Type = (AINodeType)ReadU64Line(&state, "TYPE");
		node.Index = ReadU64Line(&state, "INDEX");
		node.Parent = ReadU64Line(&state, "PARENT");
		node.NextSibling = ReadU64Line(&state, "NEXT_SIBLING");
		node.PrevSibling = ReadU64Line(&state, "PREV_SIBLING");
		node.FirstChild = ReadU64Line(&state, "FIRST_CHILD");
		node.EditorPosition = ReadVector2Line(&state, "EDITOR_POSITION");

		switch (node.Type)
		{
		case AINodeType_Root:
		case AINodeType_Selector:
		case AINodeType_Sequence:
			break;
		case AINodeType_Idle:
			node.Idle.Duration = ReadF32Line(&state, "IDLE_DURATION");
			break;
		case AINodeType_Wander:
			node.Wander.Speed = ReadF32Line(&state, "WANDER_SPEED");
			break;
		}

		allocatedTemplate->Nodes[node.Index] = node;
	}

	allocatedTemplate->IsDirty = false;

	return true;
}
#pragma endregion