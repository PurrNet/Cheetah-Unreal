#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "PurrMatch.h"
#include "PurrSessionNodes.generated.h"

// UPurrMatch's Open, Join and ConnectTo as Blueprint nodes that go on once it's known how they went. Unreal gives both ends
// of such a node the same pins: Room has the code where it went well, and Reason and Message why it didn't.

/** How it went: Room is the match's code where it went well, and Reason and Message why it didn't. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FPurrSessionNodeDone, const FString&, Room, EPurrDisconnectReason, Reason, const FString&, Message);

/** What Join Match, Connect To Match and Open Match have in common. */
UCLASS(Abstract)
class PURR_API UPurrSessionNode : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	virtual void Activate() override;

protected:
	using FAsks = TFunction<void(UPurrMatch& Match, const FPurrSessionDone& Done)>;
	FAsks Asks;
	virtual void Over(const FPurrSessionResult& Result) {}

	template <typename TNode>
	static TNode* Make(const UObject* WorldContext, FAsks Asks)
	{
		TNode* Node = NewObject<TNode>();
		Node->Asks = MoveTemp(Asks);
		Node->RegisterWithGameInstance(WorldContext); // It outlives the level it was asked in
		return Node;
	}
};

/** Join Match and Connect To Match: nodes that go on once this machine is in the match, or isn't. */
UCLASS()
class PURR_API UPurrJoinMatch : public UPurrSessionNode
{
	GENERATED_BODY()

public:
	/** This machine is in the match. */
	UPROPERTY(BlueprintAssignable)
	FPurrSessionNodeDone OnJoined;

	/** It isn't: Message has why, in words to show the player. */
	UPROPERTY(BlueprintAssignable)
	FPurrSessionNodeDone OnFailed;

	/**
	 * Joins the match in the room with this code. In a menu, set Level to the level to play: the menu stays until this machine is
	 * in the match, and then the level opens. If it fails, the menu stays. Without Level, it joins from this level.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContext"))
	static UPurrJoinMatch* JoinMatch(const UObject* WorldContext, const FString& Code, TSoftObjectPtr<UWorld> Level);

	/** Joins the match at an address, as Join Match does by a code. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContext"))
	static UPurrJoinMatch* ConnectToMatch(const UObject* WorldContext, const FString& Address, TSoftObjectPtr<UWorld> Level, int32 Port = 7777);

protected:
	virtual void Over(const FPurrSessionResult& Result) override { (Result.bOk ? OnJoined : OnFailed).Broadcast(Result.Room, Result.Reason, Result.Message); }
};

/** Open Match: a node that goes on once others can join, or can't. */
UCLASS()
class PURR_API UPurrOpenMatch : public UPurrSessionNode
{
	GENERATED_BODY()

public:
	/** Others can join the match, with Room. */
	UPROPERTY(BlueprintAssignable)
	FPurrSessionNodeDone OnOpened;

	/** They can't: Message has why, in words to show the player. */
	UPROPERTY(BlueprintAssignable)
	FPurrSessionNodeDone OnFailed;

	/**
	 * Lets other machines join the match. In a menu, set Level to the level to play: the menu stays until others can join, and then
	 * the level opens. If it fails, the menu stays. Without Level, it opens this level's match. Port 0 is the default one.
	 * Code is a room code of your own, like K7QF2M. Leave it empty for a random one.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Session", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContext"))
	static UPurrOpenMatch* OpenMatch(const UObject* WorldContext, TSoftObjectPtr<UWorld> Level, int32 Port = 0, const FString& Code = TEXT(""));

protected:
	virtual void Over(const FPurrSessionResult& Result) override { (Result.bOk ? OnOpened : OnFailed).Broadcast(Result.Room, Result.Reason, Result.Message); }
};
