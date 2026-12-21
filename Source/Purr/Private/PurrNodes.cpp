#include "PurrNodes.h"

#include "PurrModule.h"
#include "UObject/UnrealType.h"

DEFINE_FUNCTION(UPurrMatchNodes::execMatchSend)
{
	Stack.StepCompiledIn<FProperty>(nullptr);
	P_FINISH;
	Purr::OnlySimulated(TEXT("Match Send"));
}

DEFINE_FUNCTION(UPurrMatchNodes::execMatchSendTo)
{
	P_GET_OBJECT(ASimulatedActor, Target);
	Stack.StepCompiledIn<FProperty>(nullptr);
	P_FINISH;
	Purr::OnlySimulated(TEXT("Match Send To"));
}

DEFINE_FUNCTION(UPurrInputNodes::execSetInput)
{
	P_GET_OBJECT(UObject, WorldContextObject);
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FProperty>(nullptr);
	const FStructProperty* Type = CastField<FStructProperty>(Stack.MostRecentProperty);
	const void* Value = Stack.MostRecentPropertyAddress;
	P_FINISH;
	P_NATIVE_BEGIN;
	if (Type && Value)
	{
		Purr::SetInput(*Type->Struct, Value, WorldContextObject);
	}
	else
	{
		UE_LOG(LogPurr, Error, TEXT("Set Input in %s is wired to what isn't a struct, so it did nothing. Wire a C++ struct that derives from FMatchInput."), *GetNameSafe(WorldContextObject));
	}
	P_NATIVE_END;
}
