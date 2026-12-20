#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "MatchAuthenticator.generated.h"

class UPurrMatch;

/** A player waiting to be let into the match: give it back to Accept or Deny. */
USTRUCT(BlueprintType)
struct PURR_API FJoiningPlayer
{
	GENERATED_BODY()

	uint64 Id = 0;
};

/**
 * Who may join a match. The machine that joins sends what proves who its player is, and the machine that hosts checks it.
 * Name your class in Project Settings > Plugins > PurrNet Cheetah > Authenticator. Both events may answer later, as from an HTTP
 * request's callback, within 30 seconds.
 */
UCLASS(Abstract, Blueprintable)
class PURR_API UMatchAuthenticator : public UObject
{
	GENERATED_BODY()

public:
	/** On the machine that joins: answer with SendPayload or FailPayload. */
	UFUNCTION(BlueprintNativeEvent, Category = "Cheetah|Who Joins")
	void GetClientPayload();

	/** On the machine that hosts: answer with Accept or Deny. Payload comes from another machine, so trust nothing in it. */
	UFUNCTION(BlueprintNativeEvent, Category = "Cheetah|Who Joins")
	void ValidateClientPayload(const FString& Payload, FJoiningPlayer Player);

	/** Sends what proves who this machine's player is, up to 4,096 bytes. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Who Joins")
	void SendPayload(const FString& Payload);

	/** There's nothing to send, so this machine doesn't join. OnDisconnected says Message. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Who Joins")
	void FailPayload(const FString& Message);

	/**
	 * Lets the player in. Account must be unique to the player and never change, like a Steam ID. A player who joins again
	 * with the same account gets their place back.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Who Joins")
	void Accept(FJoiningPlayer Player, const FString& Account);

	/** Refuses the player and shows them Message, up to 255 bytes. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Who Joins")
	void Deny(FJoiningPlayer Player, const FString& Message);

	virtual UWorld* GetWorld() const override;

private:
	UPurrMatch* Match() const; // Null once its match is over
};
