#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Bullet.generated.h"

class AHero;

/** Flies straight until it meets something. It damages heroes and targets, pushes crates, and is gone. */
UCLASS()
class PURRARENA_API ABullet : public ASimulatedActor
{
	GENERATED_BODY()

public:
	ABullet();

	UPROPERTY(EditAnywhere, Category = "Bullet") float Speed = 1600;
	UPROPERTY(EditAnywhere, Category = "Bullet") float Push = 300;
	UPROPERTY() int32 Life = 60;
	UPROPERTY() bool bSpent = false;
	UPROPERTY() TObjectPtr<AHero> Shooter;

	SIMULATE() void Fly();
	ON(Touched) void Hit(const FTouched& Touch);

	virtual void BeginPlay() override; // This machine's: its color
};
