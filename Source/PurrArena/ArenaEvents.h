#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "ArenaEvents.generated.h"

class AHero;

/** A bullet hit this Actor. */
USTRUCT()
struct FDamaged : public FMatchEvent
{
	GENERATED_BODY()
	UPROPERTY() int32 Amount = 1;
	UPROPERTY() TObjectPtr<AHero> From;
};

/** This hero brought something down. */
USTRUCT()
struct FScored : public FMatchEvent
{
	GENERATED_BODY()
	UPROPERTY() int32 Points = 1;
};

/** Everything goes back to its start. */
USTRUCT()
struct FRestarted : public FMatchEvent
{
	GENERATED_BODY()
};
