#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "PurrPlayerSpawner.generated.h"

/**
 * Spawns the Player Class for each player who joins the match, and gives it to them: put one in the level. They appear at
 * its Spawn Points in turn, or at the level's Player Starts where it has none.
 */
UCLASS(ClassGroup = (Purr), HideCategories = (Collision, Input, HLOD, WorldPartition, LevelInstance, Cooking))
class PURR_API APurrPlayerSpawner : public ASimulatedActor
{
	GENERATED_BODY()

public:
	APurrPlayerSpawner();

	/** Spawned for each player who joins, who then owns it: a simulated class, or a Blueprint of one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Player Spawner")
	TSubclassOf<ASimulatedActor> PlayerClass;
	/** Where players appear, in turn, measured from this Actor: drag each mark in the level. With none, at the level's Player Starts, and with none of those, here. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Player Spawner", meta = (MakeEditWidget))
	TArray<FTransform> SpawnPoints;
	/** Destroys a player's Actor when they leave the match. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Player Spawner")
	bool bDespawnOnLeave = true;

protected:
	ON(PlayerJoined) void Joined(FPlayerID Player)
	{
		if (!PlayerClass) return;
		// Theirs is there yet where a checkpoint was loaded, which sends no PlayerLeft
		ASimulatedActor* Last = Players.FindRef(Player);
		if (bDespawnOnLeave && IsValid(Last)) Last->Destroy();
		FTransform At = GetActorTransform();
		if (SpawnPoints.Num() > 0)
		{
			At = SpawnPoints[Next % SpawnPoints.Num()] * At;
			Next++;
		}
		ASimulatedActor* Made = Match::Spawn(PlayerClass, At.GetLocation(), At.GetRotation());
		Made->GiveOwnership(Player);
		Players.Add(Player, Made);
	}

	ON(PlayerLeft) void Left(FPlayerID Player)
	{
		ASimulatedActor* Theirs = Players.FindRef(Player);
		Players.Remove(Player);
		if (bDespawnOnLeave && IsValid(Theirs)) Theirs->Destroy();
	}

	UPROPERTY()
	int32 Next = 0;
	UPROPERTY()
	TMap<FPlayerID, TObjectPtr<ASimulatedActor>> Players;
};
