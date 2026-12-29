#pragma once

#include "CoreMinimal.h"
#include "WorldPartition/WorldPartitionHandle.h"

class AActor;
class UWorld;

/**
 * What the editor leaves unloaded of a level, loaded for as long as this is there: a World Partition's Actors, whose
 * regions nobody has open, and what its Level Instances hold. The match has the whole level, whoever looks at it.
 */
class FPurrWhole
{
public:
	/** The simulated Actors, which the level's match begins with. bScenery: and all a body may meet, but the Actors that FPurrBodies::Knows. bGround: and the cells of its NavMeshes. */
	explicit FPurrWhole(UWorld* Level, bool bScenery = false, bool bGround = false);
	~FPurrWhole();
	FPurrWhole(const FPurrWhole&) = delete;

	/** The packages of the Actors left unloaded, as they're known. */
	TArray<FName> Left;
	/** The package that was loaded for Actor to be there: its own, or that of the Level Instance it's in. None for one that was loaded. */
	FName LoadedFor(const AActor& Actor) const;

	/** Whether Actor is there as the level opens, and not on a Data Layer that is activated later. */
	static bool Begins(const AActor& Actor);
	/** The Level Instance that Actor is in, if any. */
	static const AActor* InstanceOf(const AActor& Actor);
	/** The level that a Level Instance shows, by its package. */
	static FName LevelOf(const AActor& Instance);

private:
	TArray<FWorldPartitionReference> Loaded;
	TSet<FName> Packages; // Of those
};
