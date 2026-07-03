#include "Serialization.h"
#include <SDL3/SDL_Log.h>
#include <Platform.h>

#define SERIALIZE_TYPE(_typeName) void Serialize(LBPSerializer* serializer, _typeName* datum)
#define SERIALIZE_END

#define SERIALIZE_PRIMITIVE_TYPE(_typeName) \
	SERIALIZE_TYPE(_typeName) \
	{ \
		if (serializer->IsWriting) \
		{ \
			*(ALLOC(serializer->WritingArena, _typeName, 1)) = *datum; \
			serializer->WritingResult.Size += sizeof(_typeName); \
		} \
		else \
		{ \
			*datum = *((_typeName*)(serializer->ReadingData.Chars + serializer->ReadingHeadOffset)); \
			serializer->ReadingHeadOffset += sizeof(_typeName); \
		} \
	} \
	SERIALIZE_END

#define SERIALIZE_TYPE_INCLUDING_VERSION(_typeName) \
	bool SerializeIncludingVersion(LBPSerializer* serializer, _typeName* datum) \
	{ \
		if (serializer->IsWriting) \
		{ \
			serializer->DataVersion = SV_Latest; \
		} \
		\
		Serialize(serializer, &serializer->DataVersion); \
		\
		if (serializer->DataVersion > SV_Latest) \
		{ \
			return false; \
		} \
		else \
		{ \
			Serialize(serializer, datum); \
			return true; \
		}\
	} \
	SERIALIZE_END


#define ADD(_versionAdded, _fieldName) \
	if (serializer->DataVersion >= (_versionAdded)) \
	{ \
		Serialize(serializer, &(datum->_fieldName)); \
	}

#define REM(_versionAdded, _versionRemoved, _type, _fieldName, _defaultValue) \
	_type _fieldName = _defaultValue; \
	if (serializer->DataVersion >= (_versionAdded) && serializer->DataVersion < (_versionRemoved)) \
	{ \
		Serialize(serializer, &(_fieldName)); \
	}


extern GameMemory g_GameMemory;


SERIALIZE_PRIMITIVE_TYPE(u8)
SERIALIZE_PRIMITIVE_TYPE(i8)
SERIALIZE_PRIMITIVE_TYPE(u16)
SERIALIZE_PRIMITIVE_TYPE(i16)
SERIALIZE_PRIMITIVE_TYPE(u32)
SERIALIZE_PRIMITIVE_TYPE(i32)
SERIALIZE_PRIMITIVE_TYPE(u64)
SERIALIZE_PRIMITIVE_TYPE(i64)
SERIALIZE_PRIMITIVE_TYPE(f32)
SERIALIZE_PRIMITIVE_TYPE(f64)
SERIALIZE_PRIMITIVE_TYPE(bool)
SERIALIZE_PRIMITIVE_TYPE(glm::vec2)
SERIALIZE_PRIMITIVE_TYPE(glm::vec3)
SERIALIZE_PRIMITIVE_TYPE(glm::vec4)
SERIALIZE_PRIMITIVE_TYPE(glm::quat)
SERIALIZE_PRIMITIVE_TYPE(glm::mat4x4)
SERIALIZE_PRIMITIVE_TYPE(Transform)

SERIALIZE_TYPE(String)
{
	if (serializer->IsWriting)
	{
		u64* sizePtr = ALLOC(serializer->WritingArena, u64, 1);
		*sizePtr = datum->Size;

		serializer->WritingResult.Size += sizeof(u64);

		char* charsPtr = ALLOC(serializer->WritingArena, char, datum->Size);
		memcpy(charsPtr, datum->Chars, datum->Size);

		serializer->WritingResult.Size += sizeof(char) * datum->Size;
	}
	else
	{
		u64* sizePtr = (u64*)(serializer->ReadingData.Chars + serializer->ReadingHeadOffset);
		datum->Size = *sizePtr;

		serializer->ReadingHeadOffset += sizeof(u64);

		char* charsPtr = (char*)(serializer->ReadingData.Chars + serializer->ReadingHeadOffset);
		datum->Chars = ALLOC(g_GameMemory.FrameArena, char, datum->Size);
		memcpy(datum->Chars, charsPtr, datum->Size);

		serializer->ReadingHeadOffset += sizeof(char) * datum->Size;
	}
}
SERIALIZE_END


SERIALIZE_TYPE(Collider)
{
	ADD(SV_Initial, Type);

	ADD(SV_Initial, Center);

	switch (datum->Type)
	{
		case ColliderType_Box:
		{
			ADD(SV_Initial, Box.HalfSize);
		}
		break;

		case ColliderType_Sphere:
		{
			ADD(SV_Initial, Sphere.Radius);
		}
		break;
	}
}
SERIALIZE_END


SERIALIZE_TYPE(AINode_Idle)
{
	ADD(SV_Initial, Duration);
}
SERIALIZE_END


SERIALIZE_TYPE(AINode_Wander)
{
	ADD(SV_Initial, Speed);
	ADD(SV_Initial, WaypointCount);
	for (i32 i = 0; i < datum->WaypointCount; i++)
	{
		ADD(SV_Initial, Waypoints[i]);
	}
}
SERIALIZE_END


SERIALIZE_TYPE(AINode)
{
	ADD(SV_Initial, Type);

	ADD(SV_Initial, Index);
	ADD(SV_Initial, Parent);
	ADD(SV_Initial, NextSibling);
	ADD(SV_Initial, PrevSibling);
	ADD(SV_Initial, FirstChild);

	ADD(SV_Initial, Overridable);
	ADD(SV_Initial, EditorPosition);

	switch (datum->Type)
	{
		case AINodeType_Idle:
		{
			ADD(SV_Initial, Data.Idle);
		}
		break;

		case AINodeType_Wander:
		{
			ADD(SV_Initial, Data.Wander);
		}
		break;
	}
}
SERIALIZE_END


SERIALIZE_TYPE(BehaviourTreeTemplate)
{
	ADD(SV_Initial, Id);
	ADD(SV_Initial, Name);
	ADD(SV_Initial, FurthermostNodeIndex);
		
	// NOTE(yarik): Includes Invalid and Root AI Nodes
	ADD(SV_Initial, NodeCount);

	// NOTE(yarik): Includes Invalid and Root AI Nodes
	for (i32 i = 0; i <= datum->FurthermostNodeIndex; i++)
	{
		ADD(SV_Initial, Nodes[i]);
	}
}
SERIALIZE_END

SERIALIZE_TYPE_INCLUDING_VERSION(BehaviourTreeTemplate)


SERIALIZE_TYPE(Entity)
{
	ADD(SV_Initial, Type);
	ADD(SV_Initial, Handle);
	ADD(SV_Initial, Flags);
	
	ADD(SV_Initial, Name);
	
	ADD(SV_Initial, Parent);
	ADD(SV_Initial, FirstChild);
	ADD(SV_Initial, PrevSibling);
	ADD(SV_Initial, NextSibling);

	ADD(SV_Initial, Enabled);

	ADD(SV_Initial, Transform);

	ADD(SV_Initial, Components);

	ADD(SV_Initial, Graphics.ModelId);
	ADD(SV_Initial, Graphics.MaterialsCount);
	for (i32 i = 0; i < datum->Graphics.MaterialsCount; i++)
	{
		ADD(SV_Initial, Graphics.MaterialsIds[i]);
	}

	ADD(SV_Initial, Rigidbody.BodyType);
	ADD(SV_Initial, Rigidbody.Collider);

	ADD(SV_Initial, AI.IsActive);
	ADD(SV_Initial, AI.BehaviourTree.TemplateId); // CONSIDER(yarik): Serialize whole BT
	ADD(SV_Initial, AI.NodeOverridesCount);
	for (i32 i = 0; i < datum->AI.NodeOverridesCount; i++)
	{
		ADD(SV_Initial, AI.NodeOverrides[i]);
	}

	switch (datum->Type)
	{
		case EntityType_Door:
		{
			ADD(SV_Initial, Data.Door.Type);
		}
		break;

		case EntityType_Room:
		{
			ADD(SV_Initial, Data.Room.Type);
			ADD(SV_Initial, Data.Room.VerticesCount);
			for (i32 i = 0; i < datum->Data.Room.VerticesCount; i++)
			{
				ADD(SV_Initial, Data.Room.Vertices[i]);
			}
		}
		break;
	}
	
	ADD(SV_Initial, Alive);
}
SERIALIZE_END

SERIALIZE_TYPE_INCLUDING_VERSION(Entity)


bool SerializeToFile(Path filePath, BehaviourTreeTemplate* treeTemplate, Arena* arena)
{
	// TODO(yarik): Replace with dedicated Serialization Arena
	Arena* tempArena = g_GameMemory.FrameArena;
	Marker marker = Arena_Marker(tempArena);

	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = true;
	serializer.WritingArena = g_GameMemory.FrameArena;
	serializer.WritingResult.Chars = (char*)marker;

	if (!SerializeIncludingVersion(&serializer, treeTemplate))
	{
		Assert(false && "Sanity check");
		return false;
	}

	String serialized = serializer.WritingResult;
	bool success = File_Write(filePath, serialized.Chars, serialized.Size);

	Arena_Free(serializer.WritingArena, marker);

	return success;
}

bool DeserializeFromMemory(String readingData, BehaviourTreeTemplate* outTreeTemplate, Arena* arena)
{
	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = false;
	serializer.ReadingData = readingData;
	serializer.ReadingHeadOffset = 0;

	bool success = SerializeIncludingVersion(&serializer, outTreeTemplate);
	
	if (success)
	{
		outTreeTemplate->Name = Str_Copy(outTreeTemplate->Name, arena);
	}
	else
	{
		*outTreeTemplate = BehaviourTreeTemplate{};
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Trying to serialize FUTURE version of TreeTemplate here.\n"
			"Latest Version: %u. Serialized version: %u",
			SV_Latest, serializer.DataVersion);
	}

	return success;
}

bool DeserializeFromFile(Path filePath, BehaviourTreeTemplate* outTreeTemplate, Arena* arena)
{
	// TODO(yarik): Replace with dedicated Serialization Arena
	Arena* tempArena = g_GameMemory.FrameArena;
	Marker marker = Arena_Marker(tempArena);

	String readingData = String{};
	readingData.Chars = (char*)File_Read(filePath, Wrap(AllocatorType::Arena, tempArena), &readingData.Size);

	if (readingData.Size < 1)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Tried to deserialize empty TreeTemplate file.\n"
			"File Path: " STR_FMT,
			STR_ARG(filePath.Path));
		
		*outTreeTemplate = BehaviourTreeTemplate{};

		Arena_Free(tempArena, marker);
		return false;
	}

	bool success = DeserializeFromMemory(readingData, outTreeTemplate, arena);
	if (!success)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Failed TreeTemplate File Path: " STR_FMT,
			STR_ARG(filePath.Path));
	}

	Arena_Free(tempArena, marker);

	return success;
}


bool SerializeToFile(Path filePath, Entity* entity, Arena* arena)
{
	// TODO(yarik): Replace with dedicated Serialization Arena
	Arena* tempArena = g_GameMemory.FrameArena;
	Marker marker = Arena_Marker(tempArena);

	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = true;
	serializer.WritingArena = g_GameMemory.FrameArena;
	serializer.WritingResult.Chars = (char*)marker;

	if (!SerializeIncludingVersion(&serializer, entity))
	{
		Assert(false && "Sanity check");
		return false;
	}

	String serialized = serializer.WritingResult;
	bool success = File_Write(filePath, serialized.Chars, serialized.Size);

	Arena_Free(serializer.WritingArena, marker);

	return success;
}

bool DeserializeFromMemory(String readingData, Entity* outEntity, Arena* arena)
{
	LBPSerializer serializer = LBPSerializer{};
	serializer.IsWriting = false;
	serializer.ReadingData = readingData;
	serializer.ReadingHeadOffset = 0;

	bool success = SerializeIncludingVersion(&serializer, outEntity);
	
	if (success)
	{
		outEntity->Name = Str_Copy(outEntity->Name, arena);
	}
	else
	{
		*outEntity = Entity{};
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Trying to serialize FUTURE version of Entity here.\n"
			"Latest Version: %u. Serialized version: %u",
			SV_Latest, serializer.DataVersion);
	}

	return success;
}

bool DeserializeFromFile(Path filePath, Entity* outEntity, Arena* arena)
{
	// TODO(yarik): Replace with dedicated Serialization Arena
	Arena* tempArena = g_GameMemory.FrameArena;
	Marker marker = Arena_Marker(tempArena);

	String readingData = String{};
	readingData.Chars = (char*)File_Read(filePath, Wrap(AllocatorType::Arena, tempArena), &readingData.Size);

	if (readingData.Size < 1)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Tried to deserialize empty Entity file.\n"
			"File Path: " STR_FMT,
			STR_ARG(filePath.Path));

		*outEntity = Entity{};

		Arena_Free(tempArena, marker);
		return false;
	}

	bool success = DeserializeFromMemory(readingData, outEntity, arena);
	if (!success)
	{
		SDL_LogError(
			SDL_LOG_CATEGORY_ERROR,
			"Failed TreeTemplate File Path: " STR_FMT,
			STR_ARG(filePath.Path));
	}

	Arena_Free(tempArena, marker);

	return success;
}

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
	Arena* Arena;
};

static NumberToHexFlags s_NumToHexFlags = NumberToHexFlags_PrependPrefix | NumberToHexFlags_CapitalHexes;

SerializedLine* WriteLine(SerializationState* state, const char* label, String value, String comment)
{
	SerializedLine* line = ALLOC(state->Arena, SerializedLine, 1);
	*line = SerializedLine{};
	line->Label = label != nullptr ? Str_Copy(Str_FromCStr(label), state->Arena) : String{};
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

SerializedLine* WriteLine_Empty(SerializationState* state)
{
	return WriteLine(state, nullptr, String{}, String{});
}

SerializedLine* WriteLine_U64(SerializationState* state, const char* label, u64 value)
{
	// Content: "hex"
	String content = Str_FromU64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "uint"
	String comment = Str_FromU64(value, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_I64(SerializationState* state, const char* label, i64 value)
{
	// Content: "hex"
	String content = Str_FromI64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "int"
	String comment = Str_FromI64(value, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_F32(SerializationState* state, const char* label, f32 value)
{
	// Content: "hex"
	String content = Str_FromF32ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "float"
	String comment = Str_FromF32(value, 6, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_F64(SerializationState* state, const char* label, f64 value)
{
	// Content: "hex"
	String content = Str_FromF64ToHex(value, s_NumToHexFlags, state->Arena);

	// Comment: "double"
	String comment = Str_FromF64(value, 6, state->Arena);

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_Bool(SerializationState* state, const char* label, bool value)
{
	// Content: "true/false"
	String content = value
		? Str_Copy(Str("true", 4), state->Arena)
		: Str_Copy(Str("false", 5), state->Arena);

	// Comment: Empty
	String comment = String{};

	return WriteLine(state, label, content, comment);
}

SerializedLine* WriteLine_String(SerializationState* state, const char* label, String value)
{
	// Content: "String"
	String content = Str_Copy(value, state->Arena);

	// Comment: Empty
	String comment = String{};

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_Vector3(SerializationState* state, const char* label, glm::vec3 value)
{
	// Content: "[ hex hex hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.z, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; char* contentEnding = ALLOC(state->Arena, char, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.z, 6, state->Arena).Size;
	comment.Size += 2; char* commentEnding = ALLOC(state->Arena, char, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_Vector2(SerializationState* state, const char* label, glm::vec2 value)
{
	// Content: "[ hex hex hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; char* contentEnding = ALLOC(state->Arena, char, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 2; char* commentEnding = ALLOC(state->Arena, char, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_Quaternion(SerializationState* state, const char* label, glm::quat value)
{
	// Content: "[ hex hex hex hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	content.Size += Str_FromF32ToHex(value.x, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.y, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.z, s_NumToHexFlags, state->Arena).Size;
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	content.Size += Str_FromF32ToHex(value.w, s_NumToHexFlags, state->Arena).Size;
	content.Size += 2; char* contentEnding = ALLOC(state->Arena, char, 2);
	contentEnding[0] = ' ';
	contentEnding[1] = ']';

	// Comment: "[ float float float float ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	comment.Size += Str_FromF32(value.x, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.y, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.z, 6, state->Arena).Size;
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	comment.Size += Str_FromF32(value.w, 6, state->Arena).Size;
	comment.Size += 2; char* commentEnding = ALLOC(state->Arena, char, 2);
	commentEnding[0] = ' ';
	commentEnding[1] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
SerializedLine* WriteLine_U32Array(SerializationState* state, const char* label, u32* array, u64 arraySize)
{
	// Content: "[ hex ... hex ]"
	String content = Str_Copy(Str("[ ", 2), state->Arena);
	for (i32 i = 0; i < arraySize; i++)
	{
		content.Size += Str_FromU64ToHex(array[i], s_NumToHexFlags, state->Arena).Size;
		content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	}
	content.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ']';

	// Comment: "[ u32 ... u32 ]"
	String comment = Str_Copy(Str("[ ", 2), state->Arena);
	for (i32 i = 0; i < arraySize; i++)
	{
		comment.Size += Str_FromU64(array[i], state->Arena).Size;
		comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ' ';
	}
	comment.Size += 1; (ALLOC(state->Arena, char, 1))[0] = ']';

	return WriteLine(state, label, content, comment);
}

// TODO(yarik): Use StringBuilder
String Serialization_Bake(SerializationState* state)
{
	String result = String{};
	for (SerializedLine* line = state->FirstLine;
		line != nullptr;
		line = line->Next)
	{
		if (line->Label.Size > 0)
		{
			result = Str_Concat(result, line->Label, state->Arena);
			result = Str_Concat(result, Str(" : ", 3), state->Arena);
			result = Str_Concat(result, line->Content, state->Arena);

			if (line->Comment.Size > 0)
			{
				result = Str_Concat(result, Str(" | ", 3), state->Arena);
				result = Str_Concat(result, line->Comment, state->Arena);
			}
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
	Arena* Arena;
};

SerializedLine ReadLine(DeserializationState* state, bool skipEmptyLines = true)
{
	// Line: "LABEL : CONTENT | COMMENT\r\n"
	SerializedLine line = SerializedLine{};
	line.Label = String{};
	line.Content = String{};
	line.Comment = String{};

	do
	{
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
				char nextCharacter = state->Serialized.Chars[i + 1];
				Assert(nextCharacter == '\n' && "Invalid line ending. Should be LF or CRLF");

				state->NextLineOffset = i + 2;
				break;
			}
			else if (character == ':' && labelContentDelimeterIndex == 0)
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
					// NOTE(yarik): Label should not have any spaces
					if (character != ' ')
					{
						if (line.Label.Chars == nullptr)
						{
							line.Label.Chars = &state->Serialized.Chars[state->NextLineOffset];
							line.Label.Size = 1;
						}
						else
						{
							line.Label.Size++;
						}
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

						if (line.Content.Chars == nullptr) // Searching for first character of Content
						{
							if (character != ' ')
							{
								line.Content.Chars = &state->Serialized.Chars[i];
								line.Content.Size = 1;
							}
						}
						else
						{
							line.Content.Size++;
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

						if (line.Comment.Chars == nullptr) // Searching for first character of Comment
						{
							if (character != ' ')
							{
								line.Comment.Chars = &state->Serialized.Chars[i];
								line.Comment.Size = 1;
							}
						}
						else
						{
							line.Comment.Size++;
						}
					}
				}
			}
		}
	} while (skipEmptyLines && line.Label.Size == 0);

	if (line.Label.Size > 0)
	{
		Assert(line.Label.Chars != nullptr && line.Label.Size > 0 && "Parsing invalid serialized line");
		Assert(line.Content.Chars != nullptr && line.Content.Size > 0 && "Parsing invalid serialized line");
	}
	else
	{
		Assert(!skipEmptyLines && "Sanity check");
		Assert(line.Label.Chars == nullptr && line.Label.Size == 0 && "Parsing invalid serialized line");
		Assert(line.Content.Chars == nullptr && line.Content.Size == 0 && "Parsing invalid serialized line");
		Assert(line.Comment.Chars == nullptr && line.Comment.Size == 0 && "Parsing invalid serialized line");
	}

	// Trim spaces from the end of the Content
	for (i32 i = line.Content.Size - 1; i >= 0; i--)
	{
		char character = line.Content.Chars[i];
		if (character == ' ')
		{
			line.Content.Size--;
		}
		else
		{
			break;
		}
	}

	// Trim spaces from the end of the Comment
	for (i32 i = line.Comment.Size-1; i >= 0; i--)
	{
		char character = line.Content.Chars[i];
		if (character == ' ')
		{
			line.Comment.Size--;
		}
		else
		{
			break;
		}
	}

	return line;
}

u64 ReadLine_U64(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToU64FromHex(line.Content);
}

i64 ReadLine_I64(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToI64FromHex(line.Content);
}

f32 ReadLine_F32(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToF32FromHex(line.Content);
}

f64 ReadLine_F64(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return Str_ToF64FromHex(line.Content);
}

bool ReadLine_Bool(DeserializationState* state, const char* expectedLabel)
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

String ReadLine_String(DeserializationState* state, const char* expectedLabel)
{
	SerializedLine line = ReadLine(state);
	Assert(Str_Compare(line.Label, Str_FromCStr(expectedLabel)) == 0);

	return line.Content;
}

glm::vec3 ReadLine_Vector3(DeserializationState* state, const char* expectedLabel)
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

glm::vec2 ReadLine_Vector2(DeserializationState* state, const char* expectedLabel)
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

glm::quat ReadLine_Quaternion(DeserializationState* state, const char* expectedLabel)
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

void ReadLine_U32Array(DeserializationState* state, const char* expectedLabel, u32* array, u32 elementCount)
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

#pragma region BehaviourTree
void SerializeAINode(SerializationState* state, AINode* node)
{
	WriteLine(state, "TYPE", Str_FromU64ToHex(node->Type, s_NumToHexFlags, state->Arena), AINodeType_ToString(node->Type));
	WriteLine_U64(state, "INDEX", node->Index);
	WriteLine_U64(state, "PARENT", node->Parent);
	WriteLine_U64(state, "NEXT_SIBLING", node->NextSibling);
	WriteLine_U64(state, "PREV_SIBLING", node->PrevSibling);
	WriteLine_U64(state, "FIRST_CHILD", node->FirstChild);
	
	WriteLine_Bool(state, "OVERRIDABLE", node->Overridable);
	WriteLine_Vector2(state, "EDITOR_POSITION", node->EditorPosition);

	switch (node->Type)
	{
		case AINodeType_Root:
		case AINodeType_Selector:
		case AINodeType_Sequence:
			break;
		case AINodeType_Idle:
			WriteLine_F32(state, "IDLE_DURATION", node->Data.Idle.Duration);
			break;
		case AINodeType_Wander:
		{
			WriteLine_F32(state, "WANDER_SPEED", node->Data.Wander.Speed);

			WriteLine_I64(state, "WANDER_WAYPOINT_COUNT", node->Data.Wander.WaypointCount);
			for (i32 i = 0; i < node->Data.Wander.WaypointCount; i++)
			{
				WriteLine_U64(state, "WANDER_WAYPOINT", node->Data.Wander.Waypoints[i]);
			}
		}
		break;
	}
}

String SerializeBehaviourTreeTemplate(BehaviourTreeTemplate* treeTemplate, Arena* arena)
{
	SerializationState state = SerializationState{};
	state.Arena = g_GameMemory.FrameArena;

	WriteLine_U64(&state, "ID", treeTemplate->Id);
	WriteLine_String(&state, "NAME", treeTemplate->Name);

	WriteLine_U64(&state, "FURTHERMOST_NODE_INDEX", treeTemplate->FurthermostNodeIndex);
	WriteLine_U64(&state, "NODE_COUNT", treeTemplate->NodeCount - 1);

	for (u32 i = 0; i <= treeTemplate->FurthermostNodeIndex; i++)
	{
		AINode* node = &treeTemplate->Nodes[i];
		if (node->Type == AINodeType_Invalid)
		{
			continue;
		}

		WriteLine_Empty(&state);

		SerializeAINode(&state, node);
	}

	return Str_Copy(Serialization_Bake(&state), arena);
}

AINode DeserializeAINode(DeserializationState* state)
{
	AINode node = AINode{};

	node.Type = (AINodeType)ReadLine_U64(state, "TYPE");
	node.Index = ReadLine_U64(state, "INDEX");
	node.Parent = ReadLine_U64(state, "PARENT");
	node.NextSibling = ReadLine_U64(state, "NEXT_SIBLING");
	node.PrevSibling = ReadLine_U64(state, "PREV_SIBLING");
	node.FirstChild = ReadLine_U64(state, "FIRST_CHILD");

	node.Overridable = ReadLine_Bool(state, "OVERRIDABLE");
	node.EditorPosition = ReadLine_Vector2(state, "EDITOR_POSITION");

	switch (node.Type)
	{
		case AINodeType_Root:
		case AINodeType_Selector:
		case AINodeType_Sequence:
			break;
		case AINodeType_Idle:
			node.Data.Idle.Duration = ReadLine_F32(state, "IDLE_DURATION");
			break;
		case AINodeType_Wander:
		{
			node.Data.Wander.Speed = ReadLine_F32(state, "WANDER_SPEED");

			node.Data.Wander.WaypointCount = ReadLine_I64(state, "WANDER_WAYPOINT_COUNT");
			for (i32 i = 0; i < node.Data.Wander.WaypointCount; i++)
			{
				node.Data.Wander.Waypoints[i] = ReadLine_U64(state, "WANDER_WAYPOINT");
			}
		}
		break;
	}

	return node;
}

bool DeserializeBehaviourTreeTemplate(String serialized, BehaviourTreeTemplate* allocatedTemplate)
{
	DeserializationState state{};
	state.Serialized = serialized;
	state.NextLineOffset = 0;
	state.Arena = g_GameMemory.FrameArena;

	allocatedTemplate->Id = ReadLine_U64(&state, "ID");
	allocatedTemplate->Name = Str_Copy(ReadLine_String(&state, "NAME"), g_GameMemory.PermanentArena);

	allocatedTemplate->FurthermostNodeIndex = ReadLine_U64(&state, "FURTHERMOST_NODE_INDEX");
	u32 serializedNodeCount = ReadLine_U64(&state, "NODE_COUNT");
	allocatedTemplate->NodeCount = serializedNodeCount + 1; // To account for the nil node

	for (u32 i = 0; i < serializedNodeCount; i++)
	{
		AINode node = DeserializeAINode(&state);
		allocatedTemplate->Nodes[node.Index] = node;
	}

	allocatedTemplate->IsDirty = false;

	return true;
}
#pragma endregion

#pragma region Entity
String SerializeEntity(EntityHandle entityHandle, Arena* arena)
{
	Entity* entity = Entity_Get(entityHandle);

	SerializationState state = SerializationState{};
	state.Arena = arena;

	WriteLine_U64(&state, "VERSION", ENTITY_VERSION);
	
	WriteLine(&state, "TYPE", Str_FromU64ToHex(entity->Type, s_NumToHexFlags, state.Arena), EntityType_ToString(entity->Type));
	WriteLine_U64(&state, "HANDLE", entity->Handle);
	WriteLine(&state, "FLAGS", Str_FromU64ToHex(entity->Flags, s_NumToHexFlags, state.Arena), String{});
	
	WriteLine_String(&state, "NAME", entity->Name);
	
	WriteLine_U64(&state, "PARENT", entity->Parent);
	WriteLine_U64(&state, "FIRST_CHILD", entity->FirstChild);
	WriteLine_U64(&state, "PREV_SIBLING", entity->PrevSibling);
	WriteLine_U64(&state, "NEXT_SIBLING", entity->NextSibling);

	WriteLine_Bool(&state, "ENABLED", entity->Enabled);

	WriteLine_Vector3(&state, "TRANSFORM_POSITION", entity->Transform.Position);
	WriteLine_Quaternion(&state, "TRANSFORM_ROTATION", entity->Transform.Rotation);
	WriteLine_Vector3(&state, "TRANSFORM_SCALE", entity->Transform.Scale);
	// "WORLD_TRS || SKIP"

	WriteLine(&state, "COMPONENTS", Str_FromU64ToHex(entity->Components, s_NumToHexFlags, state.Arena), String{});
	
	WriteLine_U64(&state, "MODEL_ID", entity->Graphics.ModelId);
	WriteLine_U64(&state, "MATERIALS_COUNT", entity->Graphics.MaterialsCount);
	WriteLine_U32Array(&state, "MATERIALS_IDS", entity->Graphics.MaterialsIds, entity->Graphics.MaterialsCount);
	
	WriteLine(&state, "RIGIDBODY_BODYTYPE", Str_FromU64ToHex(entity->Rigidbody.BodyType, s_NumToHexFlags, state.Arena), String{});
	WriteLine(&state, "RIGIDBODY_COLLIDER_TYPE", Str_FromU64ToHex(entity->Rigidbody.Collider.Type, s_NumToHexFlags, state.Arena), String{});
	WriteLine_Vector3(&state, "RIGIDBODY_COLLIDER_CENTER", entity->Rigidbody.Collider.Center);
	switch (entity->Rigidbody.Collider.Type)
	{
		case ColliderType_Invalid:
			break;

		case ColliderType_Box:
		{
			WriteLine_Vector3(&state, "RIGIDBODY_COLLIDER_BOX_HALF_SIZE", entity->Rigidbody.Collider.Box.HalfSize);
		}
		break;

		case ColliderType_Sphere:
		{
			WriteLine_F32(&state, "RIGIDBODY_COLLIDER_SPHERE_RADIUS", entity->Rigidbody.Collider.Sphere.Radius);
		}
		break;

		default:
			Assert(false && "Not Implemented");
			break;
	}
	// "RIGIDBODY || SKIP"
	
	WriteLine_Bool(&state, "AI_IS_ACTIVE", entity->AI.IsActive);
	WriteLine_U64(&state, "AI_BEHAVIOUR_TREE_TEMPLATE_ID", entity->AI.BehaviourTree.TemplateId);
	WriteLine_U64(&state, "AI_NODE_OVERRIDES_COUNT", entity->AI.NodeOverridesCount);
	for (i32 i = 0; i < entity->AI.NodeOverridesCount; i++)
	{
		WriteLine_Empty(&state);

		AINode* overwrite = &entity->AI.NodeOverrides[i];
		SerializeAINode(&state, overwrite);
	}
	
	WriteLine_Empty(&state);

	switch (entity->Type)
	{
		case EntityType_Door:
		{
			WriteLine(&state, "DATA_DOOR_TYPE", Str_FromU64ToHex(entity->Data.Door.Type, s_NumToHexFlags, state.Arena), DoorType_ToString(entity->Data.Door.Type));
		}
		break;

		case EntityType_Room:
		{
			WriteLine(&state, "DATA_ROOM_TYPE", Str_FromU64ToHex(entity->Data.Room.Type, s_NumToHexFlags, state.Arena), RoomType_ToString(entity->Data.Room.Type));
			
			WriteLine_U64(&state, "DATA_ROOM_VERTICES_COUNT", entity->Data.Room.VerticesCount);

			for (i32 i = 0; i < entity->Data.Room.VerticesCount; i++)
			{
				WriteLine_Vector3(&state, "DATA_ROOM_VERTEX", entity->Data.Room.Vertices[i]);
			}
		}
		break;
	}

	WriteLine_Empty(&state);

	WriteLine_Bool(&state, "ALIVE", entity->Alive);

	String result = Serialization_Bake(&state);
	return result;
}

Entity DeserializeEntity(String serializedEntity, Arena* arena)
{
	DeserializationState state{};
	state.Serialized = serializedEntity;
	state.NextLineOffset = 0;
	state.Arena = arena;

	u64 version = ReadLine_U64(&state, "VERSION");
	if (version != ENTITY_VERSION)
	{
		SDL_Log("Serialized entity version doesn't match up with actual version");
		return *Entity_Get(ENTITY_NIL_HANDLE);
	}

	Entity entity = Entity{};
	entity.Type = (EntityType)ReadLine_U64(&state, "TYPE");
	entity.Handle = ReadLine_U64(&state, "HANDLE");
	entity.Flags = (EntityFlags)ReadLine_U64(&state, "FLAGS");
	
	entity.Name = Str_Copy(ReadLine_String(&state, "NAME"), arena); //TODO(yarik): Copy to permanent arena
		
	entity.Parent = ReadLine_U64(&state, "PARENT");
	entity.FirstChild = ReadLine_U64(&state, "FIRST_CHILD");
	entity.PrevSibling = ReadLine_U64(&state, "PREV_SIBLING");
	entity.NextSibling = ReadLine_U64(&state, "NEXT_SIBLING");
	
	entity.Enabled = ReadLine_Bool(&state, "ENABLED");

	entity.Transform = Transform{};
	entity.Transform.Position = ReadLine_Vector3(&state, "TRANSFORM_POSITION");
	entity.Transform.Rotation = ReadLine_Quaternion(&state, "TRANSFORM_ROTATION");
	entity.Transform.Scale = ReadLine_Vector3(&state, "TRANSFORM_SCALE");
	// "WORLD_TRS || SKIP"
	
	entity.Components = (EntityComponentFlags)ReadLine_U64(&state, "COMPONENTS");

	entity.Graphics.ModelId = ReadLine_U64(&state, "MODEL_ID");
	entity.Graphics.MaterialsCount = ReadLine_U64(&state, "MATERIALS_COUNT");
	ReadLine_U32Array(&state, "MATERIALS_IDS", entity.Graphics.MaterialsIds, entity.Graphics.MaterialsCount);
	
	entity.Rigidbody.BodyType = (RigidbodyType)ReadLine_U64(&state, "RIGIDBODY_BODYTYPE");
	entity.Rigidbody.Collider.Type = (ColliderType)ReadLine_U64(&state, "RIGIDBODY_COLLIDER_TYPE");
	entity.Rigidbody.Collider.Center = ReadLine_Vector3(&state, "RIGIDBODY_COLLIDER_CENTER");
	switch (entity.Rigidbody.Collider.Type)
	{
		case ColliderType_Invalid:
			break;

		case ColliderType_Box:
		{
			entity.Rigidbody.Collider.Box.HalfSize = ReadLine_Vector3(&state, "RIGIDBODY_COLLIDER_BOX_HALF_SIZE");
		}
		break;

		case ColliderType_Sphere:
		{
			entity.Rigidbody.Collider.Sphere.Radius = ReadLine_F32(&state, "RIGIDBODY_COLLIDER_SPHERE_RADIUS");
		}
		break;

		default:
			Assert(false && "Not Implemented");
			break;
	}
	// "RIGIDBODY || SKIP"

	entity.AI = {};
	entity.AI.IsActive = ReadLine_Bool(&state, "AI_IS_ACTIVE");
	entity.AI.BehaviourTree = BehaviourTree{};
	entity.AI.BehaviourTree.TemplateId = ReadLine_U64(&state, "AI_BEHAVIOUR_TREE_TEMPLATE_ID");
	entity.AI.NodeOverridesCount = ReadLine_U64(&state, "AI_NODE_OVERRIDES_COUNT");
	for (i32 i = 0; i < entity.AI.NodeOverridesCount; i++)
	{
		entity.AI.NodeOverrides[i] = DeserializeAINode(&state);
	}

	switch (entity.Type)
	{
		case EntityType_Door:
		{
			entity.Data.Door.Type = (DoorType)ReadLine_U64(&state, "DATA_DOOR_TYPE");
		}
		break;

		case EntityType_Room:
		{
			entity.Data.Room.Type = (RoomType)ReadLine_U64(&state, "DATA_ROOM_TYPE");

			entity.Data.Room.VerticesCount = ReadLine_U64(&state, "DATA_ROOM_VERTICES_COUNT");

			for (i32 i = 0; i < entity.Data.Room.VerticesCount; i++)
			{
				entity.Data.Room.Vertices[i] = ReadLine_Vector3(&state, "DATA_ROOM_VERTEX");
			}
		}
		break;
	}
	
	entity.Alive = ReadLine_Bool(&state, "ALIVE");

	return entity;
}
#pragma endregion

#pragma region Config
String SerializeConfig(Config* config, Arena* arena)
{
	SerializationState state = SerializationState{};
	state.Arena = g_GameMemory.FrameArena;

	WriteLine_U64(&state, "VERSION", CONFIG_VERSION);
	WriteLine_Vector2(&state, "WINDOW_SIZE", config->WindowSize);
	WriteLine_String(&state, "DATA_PATH", config->DataPath);

	return Str_Copy(Serialization_Bake(&state), arena);
}

bool DeserializeConfig(String serialized, Config* outConfig, Arena* arena)
{
	DeserializationState state{};
	state.Serialized = serialized;
	state.NextLineOffset = 0;
	state.Arena = g_GameMemory.FrameArena;

	u64 version = ReadLine_U64(&state, "VERSION");
	if (version != CONFIG_VERSION)
	{
		SDL_Log("Serialized config version doesn't match up with actual version");
		return false;
	}

	outConfig->WindowSize = ReadLine_Vector2(&state, "WINDOW_SIZE");
	outConfig->DataPath = Str_Copy(ReadLine_String(&state, "DATA_PATH"), arena);

	return true;
}
#pragma endregion