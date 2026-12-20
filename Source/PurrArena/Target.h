#pragma once

#include "CoreMinimal.h"
#include "ArenaEvents.h"
#include "Simulated.h"
#include "Target.generated.h"

class UStaticMeshComponent;

/** Slides back and forth. After three hits the shooter scores, and the target is back three seconds later. */
UCLASS()
class PURRARENA_API ATarget : public ASimulatedActor
{
	GENERATED_BODY()

public:
	ATarget();

	UPROPERTY(EditAnywhere, Category = "Target") float Sway = 200;
	UPROPERTY(EditAnywhere, Category = "Target") float Pace = 1;
	UPROPERTY() int32 Hp = 3;
	UPROPERTY() bool bDown = false;
	UPROPERTY() FVector Home = FVector::ZeroVector;
	UPROPERTY() float Clock = 0;
	UPROPERTY() FMatchTask Rising;

	ON(Spawned) void Setup();
	SIMULATE() void Slide();
	ON(Damaged) void Hurt(const FDamaged& D);
	ON(Restarted) void Reset();

	// This machine's: what the player sees
	virtual void Tick(float DeltaSeconds) override;
	ON(Damaged, Local) UFUNCTION() void ShowHit(const FDamaged& D);

	UPROPERTY(VisibleAnywhere, Category = "Target") TObjectPtr<UStaticMeshComponent> Mesh;

private:
	FMatchTask RiseLater();
	void Rise();

	float Flash = 0;
};
