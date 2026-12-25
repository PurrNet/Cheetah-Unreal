#include "PurrNodes.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "PurrGiven.h"
#include "PurrMatch.h"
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

DEFINE_FUNCTION(UPurrMatchNodes::execCopyMatchField)
{
	P_GET_OBJECT(UObject, WorldContextObject);
	P_GET_OBJECT(UClass, Class);
	P_GET_OBJECT(UClass, Component);
	P_GET_PROPERTY(FNameProperty, Field);
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FArrayProperty>(nullptr);
	void* Values = Stack.MostRecentPropertyAddress;
	const FArrayProperty* Into = CastField<FArrayProperty>(Stack.MostRecentProperty);
	P_FINISH;
	if (!Into || !Values)
	{
		Stack.bArrayContextFailed = true;
		return;
	}
	P_NATIVE_BEGIN;
	const UWorld* World = GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::LogAndReturnNull);
	const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	const UPurrMatch* Match = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	FString Why;
	if (!Class || !Match || Match->CopyField(*Class, Component, Field, *Into, Values, Why) == INDEX_NONE)
	{
		FScriptArrayHelper(Into, Values).EmptyValues();
		if (!Why.IsEmpty())
		{
			UE_LOG(LogPurr, Error, TEXT("Copy Match Field in %s gave nothing: %s. Refresh the node (right-click it), and compile the Blueprint."), *GetNameSafe(WorldContextObject), *Why);
		}
	}
	P_NATIVE_END;
}

DEFINE_FUNCTION(UPurrMatchNodes::execCopyMatchResult)
{
	P_GET_OBJECT(UObject, WorldContextObject);
	Stack.MostRecentProperty = nullptr;
	Stack.MostRecentPropertyAddress = nullptr;
	Stack.StepCompiledIn<FStructProperty>(nullptr);
	const FStructProperty* Type = CastField<FStructProperty>(Stack.MostRecentProperty);
	void* Into = Stack.MostRecentPropertyAddress;
	P_FINISH;
	P_NATIVE_BEGIN;
	if (const UPurrMatch* Match = Type && Into ? Purr::RunningMatch(WorldContextObject) : nullptr)
	{
		FString Why;
		if (!Match->CopyResult(*Type->Struct, Into, Why) && !Why.IsEmpty())
		{
			UE_LOG(LogPurr, Error, TEXT("Get Match Result in %s gave nothing: %s. Set it from a simulated event with the Set Match Result node of the same structure, or read the one the match sets."), *GetNameSafe(WorldContextObject), *Why);
		}
	}
	P_NATIVE_END;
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
		UE_LOG(LogPurr, Error, TEXT("Set Input in %s is wired to what isn't a struct, so it did nothing. Wire the structure its Simulated Tick node has."), *GetNameSafe(WorldContextObject));
	}
	P_NATIVE_END;
}
