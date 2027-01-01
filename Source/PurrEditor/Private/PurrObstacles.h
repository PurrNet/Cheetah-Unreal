#pragma once

#include "CoreMinimal.h"
#include "PurrBodies.h"
#include "PurrCuts.h"
#include "PurrSaid.h"

class FPurrNavBake;
class UNavModifierComponent;

/**
 * What of the match's Actors changes its NavMeshes as it goes: a component's Dynamic Obstacle setting, a Nav Modifier, and what's
 * solid where a NavMesh's Runtime Generation is Dynamic. Each shape of one is a child of its Actor's entity (compiler/unreal/obstacles.inc).
 */
class FPurrObstacles
{
public:
	/** Fields: what `purr unreal` wrote of what the match holds, and of what its code blocks. */
	FPurrObstacles(TConstArrayView<FString> Fields, FPurrNavBake& InGround);

	/** Reads what of an Actor's does, as it's now, and tells Bodies whose place that goes by. bSpawned: code puts it in the match, and no level. */
	void Read(const AActor* Actor, bool bSpawned, FPurrBodies& Bodies);
	/** ...and writes it, once Bodies has its own children there. */
	void Write(const FPurrBodies& Bodies, TArray<FPurrBodies::FChild>& Children);
	/** One of the level's that isn't simulated, and that By points at: Build Paths has it where it stands. */
	void Stands(const AActor& Plain, const AActor& By);
	/** Those of a level's NavMeshes that nothing changes, where something of it would. After its Actors, and with none after every level and class. */
	void SayStill(const UWorld* Level = nullptr);

	/** Where a component is on its Actor, and that as the match has it: `Transform { ... };` of a child of the Actor's entity. Center and Turned are on it. */
	static FTransform OnActor(const USceneComponent& One);
	static FString Place(const AActor& Actor, const FTransform& On, const FVector& Center, const FQuat& Turned, bool bBall);

	/** Asks Unreal again what of a simulated Actor's it builds into its NavMeshes, where a change in Details may have changed that. */
	static void Edited(UObject* What, struct FPropertyChangedEvent& Event);

	/** The match has to have obstacles for it (`purr unreal --obstacles`). */
	bool bNeeds = false;
	bool bCuts = false; // Code changes what a component cuts by, so each it names says that
	TArray<FPurrSaid> Warnings;
	TSet<FString> Errors; // What stops the match

private:
	struct FShape // One of a component's, in its own space at a scale of 1 and in centimeters
	{
		FString Fields; // An obstacle's
		FVector Center = FVector::ZeroVector;
		FQuat Turn = FQuat::Identity;
		bool bBall = false;
	};
	struct FCut
	{
		Purr::ECut As = Purr::ECut::None;
		const USceneComponent* Of = nullptr;  // Whose shape it is. None for a Nav Modifier's own box
		const UActorComponent* By = nullptr;  // Who says whether it cuts and as what
		TArray<FShape> Shapes;
		TArray<FTransform> At = { FTransform::Identity }; // On the component: each instance of one that has them
		const UClass* Area = nullptr;
		TOptional<bool> Under;
		bool bCuts = false; // Now. Else code may have it do so
		int32 Form = 0;     // UnrealCut's
		int64 Blocks = 0;
	};
	static TArray<FShape> ShapesOf(const UPrimitiveComponent& One, Purr::ECut As, bool bBoxed);
	static TArray<FShape> ShapesOf(const UStaticMesh& Mesh, const UClass*& Area);
	const UClass* AreaFor(const UClass* Area, const AActor& Actor);
	void Say(const FString& Once, const FString& Why);

	FPurrNavBake& Ground;
	bool bHas = false, bModifiers = false, bFollows = false, bSwitches = false, bShifts = false, bPhysics = false;
	TArray<TPair<FString, FString>> Lines;   // Code's own FMatchNavigation::SetObstacle, by whose it is and where
	TSet<FString> Grounds;                   // Whose code gives Actors ground it makes (FMatchNavigation::SetGround)
	const AActor* Holder = nullptr;          // The one that was read last,
	TArray<FCut> Cuts;                       // ...and what it has
	FString First, FirstSpawned;             // Who's the first of the level's, and of all that code spawns, to change a NavMesh
	TSet<FString> Told;
};
