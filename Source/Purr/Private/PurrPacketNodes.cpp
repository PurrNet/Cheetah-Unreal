#include "PurrPacketNodes.h"

#include "PurrGiven.h"
#include "PurrMatch.h"
#include "PurrModule.h"

// The struct wired to a node's Packet pin, whatever it is
static const FStructProperty* TakePacket(FFrame& Stack, const void*& Value)
{
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FProperty>(nullptr);
	Value = Stack.MostRecentPropertyAddress;
	return CastField<FStructProperty>(Stack.MostRecentProperty);
}

static bool SendFrom(const UObject* In, const FStructProperty* Type, const void* Value, const TConstArrayView<FPlayerID>* Players)
{
	if (!Type || !Value)
	{
		UE_LOG(LogPurr, Error, TEXT("Send Packet in %s is wired to what isn't a struct, so it did nothing. Wire a structure to its Packet, as its Make node gives it."), *GetNameSafe(In));
		return false;
	}
	UPurrMatch* Match = Purr::RunningMatch(In);
	UE_CLOG(!Match, LogPurr, Error, TEXT("Send Packet in %s was called outside a running game, so no player gets it."), *GetNameSafe(In));
	return Match && Match->SendPacketOf(*Type->Struct, Value, Players);
}

DEFINE_FUNCTION(UPurrPacketNodes::execSendPacket)
{
	P_GET_OBJECT(UObject, WorldContextObject);
	const void* Value;
	const FStructProperty* Type = TakePacket(Stack, Value);
	P_FINISH;
	P_NATIVE_BEGIN;
	*static_cast<bool*>(RESULT_PARAM) = SendFrom(WorldContextObject, Type, Value, nullptr);
	P_NATIVE_END;
}

DEFINE_FUNCTION(UPurrPacketNodes::execSendPacketToPlayer)
{
	P_GET_OBJECT(UObject, WorldContextObject);
	const void* Value;
	const FStructProperty* Type = TakePacket(Stack, Value);
	P_GET_STRUCT(FPlayerID, Player);
	P_FINISH;
	P_NATIVE_BEGIN;
	const TConstArrayView<FPlayerID> To = MakeArrayView(&Player, 1);
	*static_cast<bool*>(RESULT_PARAM) = SendFrom(WorldContextObject, Type, Value, &To);
	P_NATIVE_END;
}

DEFINE_FUNCTION(UPurrPacketNodes::execSendPacketToPlayers)
{
	P_GET_OBJECT(UObject, WorldContextObject);
	const void* Value;
	const FStructProperty* Type = TakePacket(Stack, Value);
	P_GET_TARRAY_REF(FPlayerID, Players);
	P_FINISH;
	P_NATIVE_BEGIN;
	const TConstArrayView<FPlayerID> To = Players;
	*static_cast<bool*>(RESULT_PARAM) = SendFrom(WorldContextObject, Type, Value, &To);
	P_NATIVE_END;
}
