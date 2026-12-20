#pragma once

#include "CoreMinimal.h"
#include "ArenaEvents.h"
#include "PurrBody.h"
#include "Simulated.h"
#include "Crate.generated.h"

/** A crate heroes and bullets push. Restart puts it back. */
UCLASS()
class PURRARENA_API ACrate : public ASimulatedActor
{
	GENERATED_BODY()

public:
	ACrate();

	UPROPERTY(VisibleAnywhere, Category = "Crate") TObjectPtr<UPurrBodyComponent> Body;
	UPROPERTY() FVector Home = FVector::ZeroVector;
	UPROPERTY() FQuat Facing = FQuat::Identity;

	ON(Spawned) void Setup();
	ON(Restarted) void Reset();

	virtual void BeginPlay() override; // This machine's: its color
};
