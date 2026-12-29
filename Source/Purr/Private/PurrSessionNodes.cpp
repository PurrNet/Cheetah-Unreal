#include "PurrSessionNodes.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UPurrSessionNode::Activate()
{
	const UGameInstance* Game = RegisteredWithGameInstance.Get();
	UPurrMatch* Match = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	const FPurrSessionDone Done = FPurrSessionDone::CreateWeakLambda(this, [this](const FPurrSessionResult& Result)
	{
		Over(Result);
		SetReadyToDestroy();
	});
	if (Match)
	{
		Asks(*Match, Done);
	}
	else
	{
		Done.Execute(FPurrSessionResult{ false, EPurrDisconnectReason::Failed, TEXT("No game is running.") });
	}
}

UPurrJoinMatch* UPurrJoinMatch::JoinMatch(const UObject* WorldContext, const FString& Code, TSoftObjectPtr<UWorld> Level)
{
	return Make<UPurrJoinMatch>(WorldContext, [Code, Level = Level.GetLongPackageName()](UPurrMatch& Match, const FPurrSessionDone& Done) { Match.Join(Code, Level, Done); });
}

UPurrJoinMatch* UPurrJoinMatch::ConnectToMatch(const UObject* WorldContext, const FString& Address, TSoftObjectPtr<UWorld> Level, int32 Port)
{
	return Make<UPurrJoinMatch>(WorldContext, [Address, Port, Level = Level.GetLongPackageName()](UPurrMatch& Match, const FPurrSessionDone& Done) { Match.ConnectTo(Address, Port, Level, Done); });
}

UPurrOpenMatch* UPurrOpenMatch::OpenMatch(const UObject* WorldContext, TSoftObjectPtr<UWorld> Level, int32 Port, const FString& Code)
{
	return Make<UPurrOpenMatch>(WorldContext, [Port, Code, Level = Level.GetLongPackageName()](UPurrMatch& Match, const FPurrSessionDone& Done) { Match.Open(Level, Done, Port, Code); });
}
