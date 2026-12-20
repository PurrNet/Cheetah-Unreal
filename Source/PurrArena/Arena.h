#pragma once

#include "CoreMinimal.h"
#include "ArenaEvents.h"
#include "Simulated.h"
#include "Arena.generated.h"

/** Gives each player who joins a hero, and takes it away when they leave. The HUD's Restart button is its command. */
UCLASS()
class PURRARENA_API AArena : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Joined = 0;

	ON(PlayerJoined) void Join(FPlayerID Player);
	ON(PlayerLeft) void Leave(FPlayerID Player);
	COMMAND(WithSender) void Restart(FPlayerID Sender); // Anyone may, here

private:
	FVector Corner(int32 Index) const;
};
