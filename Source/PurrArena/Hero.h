#pragma once

#include "CoreMinimal.h"
#include "ArenaEvents.h"
#include "PurrBody.h"
#include "Simulated.h"
#include "Hero.generated.h"

class ABullet;
class UStaticMeshComponent;
class UTextRenderComponent;

/**
 * A player. Its owner moves with WASD or the arrows and fires with Space or the left mouse button. After three hits the
 * shooter scores and the player returns to its corner.
 */
UCLASS()
class PURRARENA_API AHero : public ASimulatedActor
{
	GENERATED_BODY()

public:
	AHero();

	// The match's: the same on every machine
	UPROPERTY(EditAnywhere, Category = "Hero") float Speed = 600;
	UPROPERTY() int32 Hp = 3;
	UPROPERTY() int32 Score = 0;
	UPROPERTY() int32 Number = 0;
	UPROPERTY() FVector Home = FVector::ZeroVector;
	UPROPERTY() int32 Reload = 0;

	SIMULATE(WithOwner) void Step();
	ON(Damaged) void Hurt(const FDamaged& D);
	ON(Scored) void AddScore(const FScored& S);
	ON(Restarted) void Reset();

	// This machine's: what the player sees
	virtual void Tick(float DeltaSeconds) override;
	ON(Damaged, Local) UFUNCTION() void ShowHit(const FDamaged& D);

	UPROPERTY(VisibleAnywhere, Category = "Hero") TObjectPtr<UPurrBodyComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "Hero") TObjectPtr<UStaticMeshComponent> Mesh;
	UPROPERTY(VisibleAnywhere, Category = "Hero") TObjectPtr<UStaticMeshComponent> Nose;
	UPROPERTY(VisibleAnywhere, Category = "Hero") TObjectPtr<UTextRenderComponent> Label;

	int32 HitsSeen = 0;

private:
	float Flash = 0;
};
