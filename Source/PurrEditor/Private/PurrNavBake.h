#pragma once

#include "CoreMinimal.h"
#include "PurrSaid.h"

class ARecastNavMesh;
class UPurrPathFollowing;
class UWorld;

/**
 * The NavMeshes that Nav Mesh Bounds Volumes have made of the match's levels, as packages/navigation's: what
 * FMatchNavigation::FindPath walks (compiler/unreal/navigation.inc). Of each of the project's agents that a level has one for.
 */
class FPurrNavBake
{
public:
	/** Fields: what `purr unreal` wrote of what the match holds, and of what code asks NavMeshes for. */
	explicit FPurrNavBake(TConstArrayView<FString> Fields);

	/** A line that spawns the level's surfaces, which come before its Actors. Empty for a level with no NavMesh. */
	FString Of(UWorld* Level);
	/** The match has one of the class: what it asks is held to its NavMeshes. */
	void Has(const FString& Class) { Classes.Add(Class); }
	/** ...and this one, which walks its agent's. In: the level's Actor that has it, or the class whose Actors code may spawn. */
	void Walks(const UPurrPathFollowing& Path, const UObject& In, const FString& Called);
	/** The NavMeshes go to Files, as purr bakes them. After every level. Gives the Purr the match has besides: the areas code names. */
	FString Text();

	TMap<FString, TArray<uint8>> Files; // navmeshes.purrbake (compiler/src/bake_navmeshes.h) and its map
	TArray<FPurrSaid> Errors;
	bool bGood = true;

private:
	struct FAsk // A call that asks one
	{
		FString Class, Agent, Said, At; // Its line, or the level or Blueprint it's in
		bool bWalks = false;            // A Purr Path Following, and not code
	};
	struct FNamed // An area's class, by who
	{
		FString Class, Area, At;
	};
	struct FMesh // An agent's, of a level
	{
		FString Name, Agent, Called;
		bool bFirst = false;
		double Step = 0, Radius = 0, Height = 0;
		TArray<FVector> Points;
		TArray<int32> Corners;       // Three a triangle
		TArray<const UClass*> Areas; // One a triangle
	};
	void Read(ARecastNavMesh& Nav, const UWorld& Level, FMesh& Out);
	/** Whether the match has who asks. The code is all the project's, and of a level with nobody who walks too. */
	bool IsIn(const FString& Class) const { return Class == TEXT("*") || Classes.Contains(Class); }
	const UClass* AreaOf(const ARecastNavMesh& Nav, int32 Area, const FString& Called);

	TArray<FAsk> Asks;
	TArray<FString> Grounds;               // Those whose code gives Actors ground it makes, which answers any ask (FMatchNavigation::SetGround)
	TSet<FString> Classes;                 // Those in the match, and what they derive from
	TArray<FNamed> Named;                  // The areas code names
	TArray<FMesh> All;
	TMap<FString, FString> Lines;          // Each level's, by its package: one may begin the match and be opened again
};
