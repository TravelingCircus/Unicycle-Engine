#include "KrisaCore.h"

String EntityType_ToString(EntityType type)
{
	String result;
	switch (type)
	{
		case EntityType_Nil:
			result = STR("Nil");
			break;
		case EntityType_Root:
			result = STR("Root");
			break;

#define X(name, value)\
	case EntityType_##name:\
			result = STR(#name);\
			break;

		EntityType_VALUES()
#undef X

		default:
			result = STR("EntityType_CASE IS NOT IMPLEMENTED OR INVALID");
			Assert(false && "Case for that EntityType isn't implemented or invalid");
			break;
	}
	return result;
}

String PropType_ToString(PropType type)
{
	String result;
	switch (type)
	{
		case PropType_Invalid:
			result = STR("Invalid");
			break;

#define X(name, value)\
	case PropType_##name:\
			result = STR(#name);\
			break;

		PropType_VALUES()
#undef X

		default:
			result = STR("PropType_CASE IS NOT IMPLEMENTED OR INVALID");
			Assert(false && "Case for that PropType isn't implemented or invalid");
			break;
	}
	return result;
}

String InteractType_ToString(InteractType type)
{
	String result = String{};
	switch (type)
	{
		case InteractType_Invalid:
			return STR("Invalid");
			break;

#define X(name, value)\
	case InteractType_##name:\
		result = STR(#name);\
		break;

		InteractType_VALUES()
#undef X

		default:
			result = STR("InteractType_CASE IS NOT IMPLEMENTED OR INVALID");
			Assert(false && "Case for that InteractType isn't implemented or invalid");
			break;
	}
	return result;
}