#pragma once

#include "CoreMinimal.h"
#include "PurrBodies.h"
#include "PurrSaid.h"

class FPurrNavBake;
struct FNavigationLink;

/**
 * The navigation links that aren't the NavMesh's alone: a smart one, which code switches and is told of, and those that go where a
 * simulated Actor does. Each is on an entity (compiler/unreal/links.inc): a Nav Link Proxy's smart one on that itself, which so is in the
 * match, and the others on a child of their Actor's. A simple link that stands still is in its NavMesh (PurrNavBake.h).
 */
class FPurrLinks
{
public:
	/** Fields: what `purr unreal` wrote of what the match holds, and of what its code does with links. */
	FPurrLinks(TConstArrayView<FString> Fields, FPurrNavBake& InGround);

	/** The Actors of a level that aren't simulated and that the match has to have for their links, in the order of their names. */
	TArray<const AActor*> Of(const UWorld& Level) const;
	/** An Actor's links, as it's now: Parts are on its own entity. Level: the one it's of, and none for one that code spawns. */
	void Write(const AActor& Actor, const UWorld* Level, const FPurrBodies& Bodies, TArray<FString>& Parts, TArray<FPurrBodies::FChild>& Children);
	/** Says which of a level's nobody can go over. After its Actors. */
	void Check(const UWorld& Level);
	/** ...and what of the code's does nothing. After every level and class. */
	void End();

	/** What a Nav Link Proxy's own Blueprint does that the match has nothing of, and what to do. */
	static TArray<FString> Own(const AActor& Proxy);

	/** The match has to have links for it (`purr unreal --links`). */
	bool bNeeds = false;
	TArray<FPurrSaid> Warnings;

private:
	struct FHas // One of an Actor's components with links, or a Nav Link Proxy's own simple ones
	{
		const UActorComponent* By = nullptr;
		TArray<FNavigationLink> Links;
		FTransform On; // On its Actor
		bool bSmart = false, bRelevant = true;
	};
	static TArray<FHas> LinksOf(const AActor& Actor);
	static bool Moves(const AActor& Actor);
	int32 AgentsFor(const FNavigationLink& Link, const UWorld* Level, const FString& Called);
	/** `Navigation.LinkInfo { ... }`, one for all who go over it or one for each agent. */
	void Info(const FNavigationLink& Link, bool bSmart, const AActor& Actor, const UWorld* Level, const FString& Called, TArray<FString>& Out);
	const UClass* AreaFor(const UClass* Area, const AActor& Actor, int32 Agent) const;
	void CheckOne(const FHas& Has, int32 Index, const AActor& Actor, const UWorld& Level);
	void Say(const FString& Once, const FString& Why);

	FPurrNavBake& Ground;
	bool bHas = false, bSwitches = false;
	bool bSmart = false;                   // One of them is
	TArray<TPair<FString, FString>> Hears; // Whose code hears of smart ones, and where
	TArray<TPair<FString, FString>> Lays;  // ...and whose gives an Actor links
	TSet<FString> Told;
};
