#pragma once

#include "CoreMinimal.h"
#include "PurrSaid.h"

class ARecastNavMesh;
class UPurrPathFollowing;
class UWorld;

/**
 * The NavMeshes that Nav Mesh Bounds Volumes have made of the match's levels, as packages/navigation's: what
 * FMatchNavigation::FindPath walks (compiler/unreal/navigation.inc). Of each of the project's agents that a level has one for.
 * With them the links they were built with, but those the match has on entities (PurrLinks.h).
 */
class FPurrNavBake
{
public:
	/** The ground a link's end joins, or what's nearest to it: how far beside it that is, and how far under it. */
	struct FNear
	{
		double Aside = UE_BIG_NUMBER, Under = 0;
		bool bJoins = false;
	};

	/** Fields: what `purr unreal` wrote of what the match holds, and of what code asks NavMeshes for. */
	explicit FPurrNavBake(TConstArrayView<FString> Fields);

	/** A line that spawns the level's surfaces, which come before its Actors. Empty for a level with no NavMesh. bStreamed: another streams it, whose NavMesh has it then. */
	FString Of(UWorld* Level, bool bStreamed = false);
	/** What Has, Names and Walks say next is of Whose: a class's prefab, or an asset. Of the match's levels until then. */
	void Writes(const FString& Whose) { Writing = Whose; }
	/** It has one of the class: what that asks is held to the match's NavMeshes, where a level can come to have it. */
	void Has(const FString& Class) { Held.FindOrAdd(Writing).Classes.Add(Class); }
	/** ...and names this prefab or asset, so where it is in the match that can be too. */
	void Names(const FString& Other) { Held.FindOrAdd(Writing).Names.Add(Other); }
	/** ...and has this one, which walks its agent's. In: the level's Actor that has it, or the class whose Actors code may spawn. */
	void Walks(const UPurrPathFollowing& Path, const UObject& In, const FString& Called);
	/** Whether one of the class may come to be in the match. Once all of it is written. */
	bool IsIn(const FString& Class) const { return Class == TEXT("*") || Reach(true).Classes.Contains(Class); }
	/** What the match has for an area's class (compiler/unreal/obstacles.inc): 0 for none, below 0 for one that nobody walks, and else its place among the areas and one, by a name that Text writes. */
	FString NumberOf(const UClass* Area);
	/** What changes the NavMeshes so far as the match goes, a bit each (Purr::ECut). */
	int32 By() const { return Cut; }
	/** What the match calls one of the project's agents: nothing where it's the first, who's meant where nobody is named. */
	FString AgentName(FName Agent) const { return Agent == First ? FString() : Agent.ToString().ToLower(); }
	/** Whether the agents have ground in a level, or in any with none said. A bit each, in the order of Project Settings. */
	int32 AgentsHere(const UWorld* Level = nullptr) const;
	/** ...of an agent in a level. It joins what's within Reach beside it and within Rise over or under it, and what's as far as Falls below that. */
	FNear Near(const UWorld& Level, FName Agent, const FVector& At, double Reach, double Rise, double Falls) const;
	/** How high an agent steps up there. */
	double StepOf(const UWorld& Level, FName Agent) const;
	/** The match has this smart link on an entity, or a simple one of a level that goes from From to To: no NavMesh has it too. */
	void Has(uint64 Link) { Smart.Add(Link); }
	void Has(const UWorld& Level, const FVector& From, const FVector& To);
	/** Whether a NavMesh has links of its own, or a smart one. After every level's Actors. */
	bool HasLinks(bool bSmart = false) const;
	/** The NavMeshes go to Files, as purr bakes them. After every level. Gives the Purr the match has besides: the areas code names. */
	FString Text();

	TMap<FString, TArray<uint8>> Files; // navmeshes.purrbake (compiler/src/bake_navmeshes.h) and its map
	TMap<FString, TArray<FString>> Still; // Each level's NavMeshes that nothing changes, by its package
	TArray<FString> Lines;                // Each area by its number, for the plugin's own side of the match
	TArray<FPurrSaid> Errors;
	bool bGood = true;

private:
	struct FAsk // A call that asks one
	{
		FString Class, Agent, Said, At; // Its line, or the level or Blueprint it's in
	};
	struct FWalker // A Purr Path Following
	{
		FString Whose, Agent, Said, At; // Whose: as Writes says it
	};
	struct FHeld // What a level, a class's prefab or an asset has, and what it names
	{
		TSet<FString> Classes, Names;
	};
	struct FReach // Who may be in the match
	{
		TSet<FString> Held, Classes;
	};
	struct FNamed // An area's class, by who
	{
		FString Class, Area, At;
	};
	struct FLink // One the NavMesh was built with, from a Nav Link Proxy or by Unreal itself
	{
		FVector From, To;
		double Reach = 0, Rise = 0;
		const UClass* Area = nullptr;
		uint64 Smart = 0; // Its number where someone hears who comes to it
		bool bBothWays = true;
	};
	struct FMesh // An agent's, of a level
	{
		FString Name, Agent, Called, Package;
		bool bFirst = false;
		double Step = 0, Radius = 0, Height = 0;
		TArray<FVector> Points;
		TArray<int32> Corners;       // Three a triangle
		TArray<const UClass*> Areas; // One a triangle
		TArray<FLink> Links;
	};
	struct FOwn // A simple link that's on an entity
	{
		FString Package;
		FVector From, To;
	};
	/** Whether the NavMesh's own is what the match takes: not on an entity. */
	bool IsBaked(const FMesh& Mesh, const FLink& Link) const;
	const FMesh* MeshOf(const UWorld& Level, FName Agent) const;
	void Read(ARecastNavMesh& Nav, const UWorld& Level, FMesh& Out);
	/** Those the levels have, and what these name or their code spawns, and so on. The code and the assets are all the project's, and of a level with nobody who walks too. */
	FReach Reach(bool bAnyone) const; // bAnyone: ...and what a function any code may call spawns, which nothing of this match may call
	const UClass* AreaOf(const ARecastNavMesh& Nav, int32 Area, const FString& Called);

	TArray<FAsk> Asks;
	TArray<FString> Grounds;               // Those whose code gives Actors ground it makes, which answers any ask (FMatchNavigation::SetGround)
	TArray<FWalker> Walkers;
	TMap<FString, FHeld> Held;             // By whose it is: the levels' under no name
	TMultiMap<FString, FString> Spawns;    // The prefabs a class's code spawns, `*` for a function any may call
	FString Writing;
	TArray<FNamed> Named;                  // The areas code names
	TArray<FMesh> All;
	TArray<FNamed> Classes;                // ...and those it names the classes of
	TArray<const UClass*> Used;            // Those of what the match's Actors change the ground to, which may have none yet
	TSet<uint64> Smart;                    // The links that are on entities, smart ones by their number
	TArray<FOwn> Own;
	FName First;                           // The agent that who names none is, as the first level has it
	TMap<FString, int32> Modes;            // What changes each agent's of the levels that aren't streamed
	bool bObstacles = false, bCosts = false; // Something may change them, and code's own ground has their costs
	bool bAgents = false;                  // Code's own links are for some of the agents
	int32 Cut = 0;
	TMap<FString, FString> Made;           // Each level's, by its package: one may begin the match and be opened again
};
