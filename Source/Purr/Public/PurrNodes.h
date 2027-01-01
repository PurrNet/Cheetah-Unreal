#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Simulated.h"
#include "PurrNodes.generated.h"

// `Match::` and `Input::` as Blueprint nodes, for graphs that begin at a simulated event. The editor writes those graphs
// as simulated C++ (PurrBlueprints.cpp), so none of these runs: called from another graph, each says so.

/** The match, as nodes for graphs that begin at a simulated event. */
UCLASS()
class PURR_API UPurrMatchNodes : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** A tick's length, in seconds, by the match's time scale: what moves by it slows down and pauses with the match. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchDeltaTime() { return Match::DeltaTime(); }

	/** Seconds since the match began, by its time scale: it stands still while the match is paused. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchTime() { return Match::Time(); }

	/** Ticks since the match began. A time scale doesn't change them. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static int32 MatchTick() { return Match::Tick(); }

	/** How fast the match goes, on every machine: 0 pauses it, 1 is its normal speed, and a number between slows it down. Set Global Time Dilation stays this machine's. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static void MatchSetTimeScale(float Scale = 1) { Match::SetTimeScale(Scale); }

	/** What Match Set Time Scale last set, 1 until it does. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchTimeScale() { return Match::TimeScale(); }

	/** The physics step's length, in seconds, which the time scale doesn't change. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchFixedDeltaTime() { return Match::FixedDeltaTime(); }

	/** Seconds the physics has gone through. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchFixedTime() { return Match::FixedTime(); }

	/** A tick's length, in seconds, whatever the time scale: for a menu's timer in a paused match. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchUnscaledDeltaTime() { return Match::UnscaledDeltaTime(); }

	/** Seconds since the match began, whatever the time scale was. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchUnscaledTime() { return Match::UnscaledTime(); }

	/** Seconds of Match Time since simulated code last opened a level, or since the match began. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static float MatchTimeSinceLevelLoad() { return Match::TimeSinceLevelLoad(); }

	/** Ends the match for everyone, at this tick's end. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static void MatchFinish() { Match::Finish(); }

	/** A whole number from Min to Max, both included, the same on every machine. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static int32 MatchRandomInteger(int32 Min, int32 Max) { return Match::RandRange(Min, Max); }

	/** The same on every machine. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static float MatchRandomFloat(float Min = 0, float Max = 1) { return Match::FRandRange(Min, Max); }

	/**
	 * The match's collision as the player who owns this Actor saw it, so a shot is fair to who fired it. Wire Past to the Past
	 * of a trace or an overlap (its arrow opens it). False where that's further back than Max Rewind (Project Settings >
	 * Plugins > PurrNet Cheetah). What can be shot has Rewind ticked on its Purr Body.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (Keywords = "lag compensation"))
	static bool MatchRewind(FMatchRewind& Past) { return Match::Rewind(Past); }

	/**
	 * The first of the match's collision from Start to End that blocks Channel. Break Hit for where, and whose it is. It passes
	 * by Ignore, and by each Actor of an array wired to Actors To Ignore (its arrow opens it).
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Line Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "raycast"))
	static bool MatchLineTrace(FVector Start, FVector End, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::LineTrace(Hit, Start, End, Ignore, Channel); }

	/** The first of the match's collision that a ball going from Start to End meets, by what blocks Channel. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Sphere Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "sweep"))
	static bool MatchSphereTrace(FVector Start, FVector End, float Radius, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::SphereTrace(Hit, Start, End, Radius, Ignore, Channel); }

	/** The first of the match's collision that a box going from Start to End, turned by Orientation, meets, by what blocks Channel. Half Size is half its size. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Box Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "sweep"))
	static bool MatchBoxTrace(FVector Start, FVector End, FVector HalfSize, FRotator Orientation, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::BoxTrace(Hit, Start, End, HalfSize, Orientation, Ignore, Channel); }

	/** The first of the match's collision that an upright capsule going from Start to End meets, by what blocks Channel. Half Height is with its round ends. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Capsule Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "sweep"))
	static bool MatchCapsuleTrace(FVector Start, FVector End, float Radius, float HalfHeight, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::CapsuleTrace(Hit, Start, End, Radius, HalfHeight, Ignore, Channel); }

	/**
	 * What an Actor's own collision would stop at, moved from Start to End as it is turned. Nothing moves. Each of its shapes
	 * meets what it collides with. What it overlaps or touches at Start is passed by.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (DisplayName = "Match Actor Sweep", DefaultToSelf = "Actor", Keywords = "sweep test component trace"))
	static bool MatchActorSweep(AActor* Actor, FVector Start, FVector End, FHitResult& Hit) { return Match::ActorSweep(Hit, Actor, Start, End); }

	/** Everything it would stop at on the way, nearest first: what two of its shapes meet is there twice. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (DisplayName = "Match Multi Actor Sweep", DefaultToSelf = "Actor", Keywords = "sweep test component trace"))
	static bool MatchActorSweepMulti(AActor* Actor, FVector Start, FVector End, TArray<FHitResult>& Hits) { return Match::ActorSweepMulti(Hits, Actor, Start, End); }

	/** What overlaps Channel from Start to End, nearest first, up to the first that blocks it, which is last. Return Value is whether something blocked it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Line Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "raycast"))
	static bool MatchLineTraceMulti(FVector Start, FVector End, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::LineTraceMulti(Hits, Start, End, Ignore, Channel); }

	/** What overlaps Channel on the way of a ball going from Start to End, nearest first, up to the first that blocks it, which is last. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Sphere Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "sweep"))
	static bool MatchSphereTraceMulti(FVector Start, FVector End, float Radius, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::SphereTraceMulti(Hits, Start, End, Radius, Ignore, Channel); }

	/** What overlaps Channel on the way of a box going from Start to End, turned by Orientation, nearest first, up to the first that blocks it, which is last. Half Size is half its size. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Box Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "sweep"))
	static bool MatchBoxTraceMulti(FVector Start, FVector End, FVector HalfSize, FRotator Orientation, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::BoxTraceMulti(Hits, Start, End, HalfSize, Orientation, Ignore, Channel); }

	/** What overlaps Channel on the way of an upright capsule going from Start to End, nearest first, up to the first that blocks it, which is last. Half Height is with its round ends. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Capsule Trace By Channel", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", Keywords = "sweep"))
	static bool MatchCapsuleTraceMulti(FVector Start, FVector End, float Radius, float HalfHeight, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::CapsuleTraceMulti(Hits, Start, End, Radius, HalfHeight, Ignore, Channel); }

	/** The first of these kinds of object from Start to End, whatever it answers to a channel. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Line Trace For Objects", DefaultToSelf = "Ignore", Keywords = "raycast", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchLineTraceForObjects(FVector Start, FVector End, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past) { return Match::LineTraceForObjects(Hit, Start, End, ObjectTypes, Ignore); }

	/** The first of these kinds of object that a ball going from Start to End meets, whatever it answers to a channel. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Sphere Trace For Objects", DefaultToSelf = "Ignore", Keywords = "sweep", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchSphereTraceForObjects(FVector Start, FVector End, float Radius, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past) { return Match::SphereTraceForObjects(Hit, Start, End, Radius, ObjectTypes, Ignore); }

	/** The first of these kinds of object that a box going from Start to End, turned by Orientation, meets, whatever it answers to a channel. Half Size is half its size. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Box Trace For Objects", DefaultToSelf = "Ignore", Keywords = "sweep", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchBoxTraceForObjects(FVector Start, FVector End, FVector HalfSize, FRotator Orientation, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past) { return Match::BoxTraceForObjects(Hit, Start, End, HalfSize, Orientation, ObjectTypes, Ignore); }

	/** The first of these kinds of object that an upright capsule going from Start to End meets, whatever it answers to a channel. Half Height is with its round ends. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Capsule Trace For Objects", DefaultToSelf = "Ignore", Keywords = "sweep", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchCapsuleTraceForObjects(FVector Start, FVector End, float Radius, float HalfHeight, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, FHitResult& Hit, FMatchRewind Past) { return Match::CapsuleTraceForObjects(Hit, Start, End, Radius, HalfHeight, ObjectTypes, Ignore); }

	/** Each of these kinds of object from Start to End, nearest first. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Line Trace For Objects", DefaultToSelf = "Ignore", Keywords = "raycast", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchLineTraceMultiForObjects(FVector Start, FVector End, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past) { return Match::LineTraceMultiForObjects(Hits, Start, End, ObjectTypes, Ignore); }

	/** Each of these kinds of object that a ball going from Start to End meets, nearest first. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Sphere Trace For Objects", DefaultToSelf = "Ignore", Keywords = "sweep", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchSphereTraceMultiForObjects(FVector Start, FVector End, float Radius, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past) { return Match::SphereTraceMultiForObjects(Hits, Start, End, Radius, ObjectTypes, Ignore); }

	/** Each of these kinds of object that a box going from Start to End, turned by Orientation, meets, nearest first. Half Size is half its size. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Box Trace For Objects", DefaultToSelf = "Ignore", Keywords = "sweep", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchBoxTraceMultiForObjects(FVector Start, FVector End, FVector HalfSize, FRotator Orientation, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past) { return Match::BoxTraceMultiForObjects(Hits, Start, End, HalfSize, Orientation, ObjectTypes, Ignore); }

	/** Each of these kinds of object that an upright capsule going from Start to End meets, nearest first. Half Height is with its round ends. Wire a Make Array to Object Types and choose them there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DisplayName = "Match Multi Capsule Trace For Objects", DefaultToSelf = "Ignore", Keywords = "sweep", AutoCreateRefTerm = "ObjectTypes,ActorsToIgnore"))
	static bool MatchCapsuleTraceMultiForObjects(FVector Start, FVector End, float Radius, float HalfHeight, const TArray<TEnumAsByte<EObjectTypeQuery>>& ObjectTypes, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<FHitResult>& Hits, FMatchRewind Past) { return Match::CapsuleTraceMultiForObjects(Hits, Start, End, Radius, HalfHeight, ObjectTypes, Ignore); }

	/** The match's Actors of a class whose collision a ball there meets, one that only overlaps too, and whether there's any. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", DeterminesOutputType = "Class", DynamicOutputParam = "Found"))
	static bool MatchSphereOverlapActors(FVector Location, float Radius, TSubclassOf<ASimulatedActor> Class, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<ASimulatedActor*>& Found, FMatchRewind Past) { return Match::SphereOverlapActors(Found, Location, Radius, Ignore); }

	/** The match's Actors of a class whose collision a box along the world's axes meets, one that only overlaps too, and whether there's any. Extent is half its size. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", DeterminesOutputType = "Class", DynamicOutputParam = "Found"))
	static bool MatchBoxOverlapActors(FVector Location, FVector Extent, TSubclassOf<ASimulatedActor> Class, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<ASimulatedActor*>& Found, FMatchRewind Past) { return Match::BoxOverlapActors(Found, Location, Extent, Ignore); }

	/** The match's Actors of a class whose collision an upright capsule meets, one that only overlaps too, and whether there's any. Half Height is with its round ends. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Traces", meta = (AdvancedDisplay = "Past,ActorsToIgnore", DefaultToSelf = "Ignore", AutoCreateRefTerm = "ActorsToIgnore", DeterminesOutputType = "Class", DynamicOutputParam = "Found"))
	static bool MatchCapsuleOverlapActors(FVector Location, float Radius, float HalfHeight, TSubclassOf<ASimulatedActor> Class, AActor* Ignore, const TArray<AActor*>& ActorsToIgnore, TArray<ASimulatedActor*>& Found, FMatchRewind Past) { return Match::CapsuleOverlapActors(Found, Location, Radius, HalfHeight, Ignore); }

	/** Puts an Actor in the match, at this tick's end. The nodes right after it can use it as any other Actor. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DeterminesOutputType = "Class"))
	static ASimulatedActor* MatchSpawn(TSubclassOf<ASimulatedActor> Class, FVector Location, FRotator Rotation) { return Match::Spawn(Class, Location, Rotation); }

	/** Says an event to every Actor that hears it. Wire a Make node of a structure made in the editor, or of a USTRUCT that derives from FMatchEvent. */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Events", meta = (CustomStructureParam = "Event"))
	static void MatchSend(const int32& Event) { checkNoEntry(); }
	DECLARE_FUNCTION(execMatchSend);

	/** Says an event to one Actor alone. */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Events", meta = (CustomStructureParam = "Event", DefaultToSelf = "Target"))
	static void MatchSendTo(ASimulatedActor* Target, const int32& Event) { checkNoEntry(); }
	DECLARE_FUNCTION(execMatchSendTo);

	/** Every Actor of a class, for a For Each Loop. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match", meta = (DeterminesOutputType = "Class"))
	static TArray<ASimulatedActor*> MatchFindAll(TSubclassOf<ASimulatedActor> Class) { return Match::FindAll<ASimulatedActor>(); }

	/** What the Copy Match Field node is, once compiled. */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Match", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", ArrayParm = "Values"))
	static void CopyMatchField(const UObject* WorldContextObject, UClass* Class, UClass* Component, FName Field, TArray<int32>& Values) { checkNoEntry(); }
	DECLARE_FUNCTION(execCopyMatchField);

	/** What the Get Match Result node is, once compiled. */
	UFUNCTION(BlueprintPure, CustomThunk, Category = "Cheetah|Match", meta = (BlueprintInternalUseOnly = "true", WorldContext = "WorldContextObject", CustomStructureParam = "Result"))
	static void CopyMatchResult(const UObject* WorldContextObject, int32& Result) { checkNoEntry(); }
	DECLARE_FUNCTION(execCopyMatchResult);

	/** What Set Match Result is, or a change to what Get Match Result gives, in a graph that isn't simulated. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (BlueprintInternalUseOnly = "true"))
	static void CantSetMatchResult() { Purr::OnlySimulated(TEXT("Set Match Result")); }

	/** Keeps an Actor in the match when Open Level opens another level, this Blueprint's own with nothing wired to it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DefaultToSelf = "Actor"))
	static void MatchKeep(ASimulatedActor* Actor) { Match::Keep(Actor); }

	/** Every player, those who join later too. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Visibility")
	static FAudience AudienceAll() { return FAudience::All(); }

	/** Nobody. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Visibility")
	static FAudience AudienceNone() { return FAudience::None(); }

	/** One player. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Visibility")
	static FAudience AudienceOnly(FPlayerID Player) { return FAudience::Only(Player); }

	/** These players. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Visibility")
	static FAudience AudienceFrom(const TArray<FPlayerID>& Players) { return FAudience::From(Players); }

	/** Adds a player to an audience kept in a variable. What it was given to before keeps the audience it had. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility")
	static void AudienceAdd(UPARAM(ref) FAudience& Audience, FPlayerID Player) { Audience.Add(Player); }

	/** Takes a player out of an audience kept in a variable. What it was given to before keeps the audience it had. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility")
	static void AudienceRemove(UPARAM(ref) FAudience& Audience, FPlayerID Player) { Audience.Remove(Player); }

	/** Whether a player is in an audience. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Visibility")
	static bool AudienceContains(FAudience Audience, FPlayerID Player) { return Audience.Contains(Player); }

	/** Which players are shown an Actor of the match. The others are never sent it: on their machines it isn't there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility", meta = (DefaultToSelf = "Actor", Keywords = "hide show secret"))
	static void MatchSetVisibility(ASimulatedActor* Actor, FAudience Audience) { Visibility::Set(Actor, Audience); }

	/** Shows an Actor of the match to a group's audience, which Match Set Group Audience changes for all in the group. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility", meta = (DefaultToSelf = "Actor", Keywords = "hide show secret"))
	static void MatchSetVisibilityGroup(ASimulatedActor* Actor, FVisibilityGroup Group) { Visibility::Set(Actor, Group); }

	/** Which players are shown one simulated component of an Actor, where they see the Actor: its hand of cards. On the others' machines Try Get Component gives nothing for it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility", meta = (DefaultToSelf = "Actor", Keywords = "hide show secret"))
	static void MatchSetComponentVisibility(ASimulatedActor* Actor, TSubclassOf<USimulatedComponent> ComponentClass, FAudience Audience) { Purr::OnlySimulated(TEXT("Match Set Component Visibility")); }

	/** Which players are shown one simulated component of an Actor, by a group's audience, which Match Set Group Audience changes for all in it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility", meta = (DefaultToSelf = "Actor", Keywords = "hide show secret"))
	static void MatchSetComponentVisibilityGroup(ASimulatedActor* Actor, TSubclassOf<USimulatedComponent> ComponentClass, FVisibilityGroup Group) { Purr::OnlySimulated(TEXT("Match Set Component Visibility Group")); }

	/** Whoever is shown the Actor is shown the component again. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility", meta = (DefaultToSelf = "Actor", Keywords = "hide show secret"))
	static void MatchResetComponentVisibility(ASimulatedActor* Actor, TSubclassOf<USimulatedComponent> ComponentClass) { Purr::OnlySimulated(TEXT("Match Reset Component Visibility")); }

	/** One audience for many Actors, a team's or a floor's. Keep it in a variable. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility")
	static FVisibilityGroup MatchCreateVisibilityGroup(FAudience Audience) { return Visibility::CreateGroup(Audience); }

	/** Who a group is, from now on: all in it are shown to them alone. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility")
	static void MatchSetGroupAudience(FVisibilityGroup Group, FAudience Audience) { Visibility::Set(Group, Audience); }

	/** No one is shown what is still in it, so give those Actors another first. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Visibility")
	static void MatchDestroyVisibilityGroup(FVisibilityGroup Group) { Visibility::DestroyGroup(Group); }

	// An endless world, in chunks around the Purr Chunk Viewers

	/** How big a chunk is, a side, in centimeters: 1600 until it's set. Set it as the match begins: the chunks there already are stay where they were. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Chunks", meta = (Keywords = "endless world stream"))
	static void MatchSetChunkSize(float Centimeters = 1600) { Chunks::SetSize(Centimeters); }

	/** How big a chunk is, a side, in centimeters. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Chunks")
	static float MatchChunkSize() { return Chunks::Size(); }

	/** How many ticks a chunk nobody is near is kept: 60 until it's set. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Chunks", meta = (Keywords = "endless world stream"))
	static void MatchSetChunkLinger(int32 Ticks = 60) { Chunks::SetLinger(Ticks); }

	/** How many ticks a chunk nobody is near is kept. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Chunks")
	static int32 MatchChunkLinger() { return Chunks::Linger(); }

	/** Which chunk a place is in, loaded or not. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Chunks")
	static FIntVector MatchChunkAt(FVector Location) { return Chunks::ChunkAt(Location); }

	/** Only the players near the chunk are shown the Actor, from now on: one Match Event Chunk Loading spawns, or one that came into it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Chunks", meta = (DefaultToSelf = "Actor", Keywords = "endless world stream show hide"))
	static void MatchAttachToChunk(ASimulatedActor* Actor, const FMatchChunk& Chunk) { Chunks::Attach(Actor, Chunk); }

	/** The middle of a chunk in the world. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Chunks")
	static FVector MatchChunkCenter(const FMatchChunk& Chunk) { return Chunk.Center(); }

	/** Its name in what is kept of it, "chunk:3,-1,0:0" for the one At 3, -1, 0 of dimension 0. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Chunks")
	static FString MatchChunkKey(const FMatchChunk& Chunk) { return Chunk.Key(); }

	// Meshes made in the match, and paths over them

	/** Adds a box to a mesh kept in a variable. False, and nothing is added, for a size below 0. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural cube"))
	static bool MatchMeshAddBox(UPARAM(ref) FMatchMesh& Mesh, FVector Center, FVector Size) { return Mesh.AddBox(Center, Size); }

	/** Adds flat ground cut into Cells each way, or a hill where Heights has one for each corner, (X + 1) * (Y + 1) of them, a row along X, then the next along Y. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural terrain plane", AutoCreateRefTerm = "Heights"))
	static bool MatchMeshAddGrid(UPARAM(ref) FMatchMesh& Mesh, FVector Center, FVector2D Size, FIntPoint Cells, const TArray<float>& Heights) { return Mesh.AddGrid(Center, Size, Cells, Heights); }

	/**
	 * Adds a ball to a mesh kept in a variable, of Segments around (3 or more) and Rings from top to bottom (2 or
	 * more). False, and nothing is added, for a number out of range.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural ball"))
	static bool MatchMeshAddSphere(UPARAM(ref) FMatchMesh& Mesh, FVector Center, float Radius = 50, int32 Segments = 16, int32 Rings = 8) { return Mesh.AddSphere(Center, Radius, Segments, Rings); }

	/** Upright, along Z. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural"))
	static bool MatchMeshAddCylinder(UPARAM(ref) FMatchMesh& Mesh, FVector Center, float Radius = 50, float Height = 100, int32 Segments = 16) { return Mesh.AddCylinder(Center, Radius, Height, Segments); }

	/** Adds all of another mesh. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural combine"))
	static void MatchMeshAppend(UPARAM(ref) FMatchMesh& Mesh, const FMatchMesh& Other) { Mesh.Append(Other); }

	/** Every vertex scaled, then turned, then moved. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural move rotate scale"))
	static void MatchMeshTransform(UPARAM(ref) FMatchMesh& Mesh, FVector Offset, FRotator Rotation, FVector Scale = FVector(1, 1, 1)) { Mesh.Transform(Offset, Rotation, Scale); }

	/** Vertices nearer than Tolerance, with the same normal and UV, made one. Gives how many went. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural merge"))
	static int32 MatchMeshWeld(UPARAM(ref) FMatchMesh& Mesh, float Tolerance = 0.1f) { return Mesh.Weld(Tolerance); }

	/** Each triangle and normal turned over. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural"))
	static void MatchMeshFlipWinding(UPARAM(ref) FMatchMesh& Mesh) { Mesh.FlipWinding(); }

	/** Gives each vertex the normal of the triangles it's a corner of. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural"))
	static void MatchMeshRecalculateNormals(UPARAM(ref) FMatchMesh& Mesh) { Mesh.RecalculateNormals(); }

	/** From its UVs and Normals: false, and nothing changed, without both. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural"))
	static bool MatchMeshRecalculateTangents(UPARAM(ref) FMatchMesh& Mesh) { return Mesh.RecalculateTangents(); }

	/** Empties the mesh. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Mesh", meta = (Keywords = "geometry procedural empty"))
	static void MatchMeshClear(UPARAM(ref) FMatchMesh& Mesh) { Mesh.Clear(); }

	/** How many triangles the mesh has. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Mesh")
	static int32 MatchMeshTriangleCount(const FMatchMesh& Mesh) { return Mesh.TriangleCount(); }

	/** Whether every index is a vertex's, every point a number, and every list is one a vertex or empty. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Mesh")
	static bool MatchMeshIsValid(const FMatchMesh& Mesh) { return Mesh.IsValid(); }

	/** The smallest box around it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Mesh")
	static FBox MatchMeshGetBounds(const FMatchMesh& Mesh) { return Mesh.GetBounds(); }

	/** Its triangles in the order Unreal draws them, for Create Mesh Section's Triangles in Event Tick or an event of this machine's. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Mesh")
	static TArray<int32> MatchMeshGetTriangles(const FMatchMesh& Mesh) { return Mesh.GetTriangles(); }

	/** The points to walk to in turn over the ground the level's Nav Mesh Bounds Volumes have made, the start's and the end's included. Agent is one of Project Settings > Navigation System's, None for the first. Area Mask has a bit for each area it may walk (Match Navigation Area Mask): -1 is every one. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh find path to location", AdvancedDisplay = "Agent,AreaMask"))
	static EPathStatus MatchNavigationFindPath(FVector From, FVector To, TArray<FVector>& Corners, FName Agent = NAME_None, int32 AreaMask = -1) { return FMatchNavigation::For(Agent).FindPath(From, To, Corners, AreaMask); }

	/** The point of that ground nearest Point. False for no ground, and it's Point then. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh project point", AdvancedDisplay = "Agent,AreaMask"))
	static bool MatchNavigationNearest(FVector Point, FVector& OnGround, FName Agent = NAME_None, int32 AreaMask = -1) { return FMatchNavigation::For(Agent).Nearest(Point, OnGround, AreaMask); }

	/** Whether that ground ends on the way from From straight to To. Stop is where, or To. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh line", AdvancedDisplay = "Agent,AreaMask"))
	static bool MatchNavigationRaycast(FVector From, FVector To, FVector& Stop, FName Agent = NAME_None, int32 AreaMask = -1) { return FMatchNavigation::For(Agent).Raycast(From, To, Stop, AreaMask); }

	/** The bit an Area Mask has for an area: Bitwise OR a few for those alone, and Bitwise NOT for all the others. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh area filter"))
	static int32 MatchNavigationAreaMask(TSubclassOf<UNavAreaBase> Area) { return FMatchNavigation::MaskOf(Area); }

	/** Gives an Actor ground made in the match, in the Actor's own space, from the next tick on (Match Nav Mesh From Mesh). It goes where the Actor does and with it, and a Purr Path Following and the nodes above walk it as they do the level's. An empty one takes away what it had. Radius is of those who walk it: what blocks the ground there is passed by that far. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh runtime dynamic surface", DefaultToSelf = "Actor", AdvancedDisplay = "Radius"))
	static void MatchNavigationSetGround(ASimulatedActor* Actor, const FMatchNavMesh& Ground, float Radius = 50) { FMatchNavigation::SetGround(Actor, Ground, Radius); }

	/** Blocks the ground where an Actor is, as long as it's there: a crate set down, a wall just built. Every path goes round it, and it goes where the Actor does. An Actor has one, and another takes its place. The level's NavMesh needs its Runtime Generation set to Dynamic Modifiers Only or Dynamic. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh runtime dynamic block hole modifier", DefaultToSelf = "Actor"))
	static void MatchNavigationSetObstacle(ASimulatedActor* Actor, const FMatchNavObstacle& Obstacle) { FMatchNavigation::SetObstacle(Actor, Obstacle); }

	/** Takes away what Match Navigation Set Obstacle gave it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh runtime dynamic block hole modifier", DefaultToSelf = "Actor"))
	static void MatchNavigationRemoveObstacle(ASimulatedActor* Actor) { FMatchNavigation::RemoveObstacle(Actor); }

	/** Gives an Actor links that paths go over from the next tick on, as a Nav Link Proxy's simple ones, in the Actor's own space: a plank just laid, a rope let down. They go where the Actor does and with it. Others take the place of those it was given, and an empty list takes them away. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh runtime dynamic link proxy jump ladder", DefaultToSelf = "Actor"))
	static void MatchNavigationSetLinks(ASimulatedActor* Actor, const TArray<FNavigationLink>& Links) { FMatchNavigation::SetLinks(Actor, Links); }

	/** What the match's AI walks over: the mesh's triangles that face up. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh"))
	static FMatchNavMesh MatchNavMeshFromMesh(const FMatchMesh& Mesh) { return FMatchNavMesh::FromMesh(Mesh); }

	/** The points to walk to in turn, the start's and the end's included, each on the ground. Area Mask has a bit for each area it may walk: -1 is every one. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh"))
	static EPathStatus MatchNavMeshFindPath(const FMatchNavMesh& Nav, FVector From, FVector To, TArray<FVector>& Corners, int32 AreaMask = -1) { return Nav.FindPath(From, To, Corners, AreaMask); }

	/** The point of the ground nearest Point, and the triangle it's on: -1 for no ground. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh project point"))
	static int32 MatchNavMeshNearest(const FMatchNavMesh& Nav, FVector Point, FVector& OnSurface, int32 AreaMask = -1) { return Nav.Nearest(Point, OnSurface, AreaMask); }

	/** Whether the ground ends on the way from From straight to To. Stop is where, or To. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match|Navigation", meta = (Keywords = "path AI nav mesh line"))
	static bool MatchNavMeshRaycast(const FMatchNavMesh& Nav, FVector From, FVector To, FVector& Stop, int32 AreaMask = -1) { return Nav.Raycast(From, To, Stop, AreaMask); }

	/** How many triangles the ground to walk on has. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match|Navigation")
	static int32 MatchNavMeshTriangleCount(const FMatchNavMesh& Nav) { return Nav.TriangleCount(); }

	/** Enters this Actor's state again at its State Machine node's next run, though it hasn't changed: Exit, then Enter. Machine is the node's Machine Name, None for the Blueprint's only one. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static void RestartStateMachine(FName Machine) { Purr::OnlySimulated(TEXT("Restart State Machine")); }

	/** Ticks since this Actor's machine entered its state: 0 in the tick it did. Machine is the node's Machine Name, None for the Blueprint's only one. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Match")
	static int32 TicksInState(FName Machine) { return Purr::Outside<int32>(TEXT("Ticks In State")); }
};

/** The devices of the player whose Actor this is. */
UCLASS()
class PURR_API UPurrInputNodes : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * What this machine's player does, from now until the next call. Wire a structure made in the editor, or a C++ struct that derives
	 * from FMatchInput, in Event Tick or where it's known. The match reads it from its Simulated Tick node, which is listed with the struct's name.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Input", meta = (CustomStructureParam = "Input", WorldContext = "WorldContextObject"))
	static void SetInput(const UObject* WorldContextObject, const int32& Input) { checkNoEntry(); }
	DECLARE_FUNCTION(execSetInput);

	/** Whether the player holds a key or a button. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchIsKeyDown(FKey Key) { return Input::IsKeyDown(Key); }

	/** Whether the player pressed a key or a button this tick. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchWasKeyJustPressed(FKey Key) { return Input::WasKeyJustPressed(Key); }

	/** Whether the player let go of a key or a button this tick. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchWasKeyJustReleased(FKey Key) { return Input::WasKeyJustReleased(Key); }

	/** Gamepad Left Thumbstick X-Axis, Mouse X and the rest. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static float MatchInputAxis(FKey Key) { return Input::Axis(Key); }

	/** Gamepad Left Thumbstick 2D-Axis, Gamepad Right Thumbstick 2D-Axis, Mouse XY 2D-Axis. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static FVector2D MatchInputAxis2D(FKey Key) { return Input::Axis2D(Key); }

	/** Whether an Enhanced Input action is Triggered, by the player's own mappings. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchActionTriggered(const UInputAction* Action) { return Input::Triggered(Action); }

	/** Whether an Enhanced Input action became Triggered this tick. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchActionStarted(const UInputAction* Action) { return Input::Started(Action); }

	/** Whether an Enhanced Input action stopped being Triggered this tick. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchActionCompleted(const UInputAction* Action) { return Input::Completed(Action); }

	/** An Axis1D action's value. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static float MatchActionAxis(const UInputAction* Action) { return Input::Axis(Action); }

	/** An Axis2D action's value. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static FVector2D MatchActionAxis2D(const UInputAction* Action) { return Input::Axis2D(Action); }

	/** An Axis3D action's value. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static FVector MatchActionAxis3D(const UInputAction* Action) { return Input::Axis3D(Action); }

	/** What a player sees, as their machine said with its input. Break it for the Location, Rotation, FOV and the rest. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input|Camera", meta = (Keywords = "view fov"))
	static FPlayerCamera MatchGetPlayerCamera(FPlayerID Player) { return FPlayerCamera::Of(Player); }

	/** Where the camera of the player whose Actor this is is, and the way it looks. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera")
	static void MatchGetPlayerViewPoint(FVector& Location, FRotator& Rotation) { Input::GetPlayerViewPoint(Location, Rotation); }

	/** The Player Controller's: the way the player whose Actor this is aims, whatever the camera does. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Input|Camera")
	static FRotator MatchGetControlRotation() { return Input::GetControlRotation(); }

	/** Where the player's pointer is in the world: a place at the camera, and the way from there. False with no pointer over the game. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (DisplayName = "Match Convert Mouse Location To World Space", Keywords = "deproject cursor"))
	static bool MatchDeprojectMousePositionToWorld(FVector& WorldLocation, FVector& WorldDirection) { return Input::DeprojectMousePositionToWorld(WorldLocation, WorldDirection); }

	/** Where a pixel of the player's screen is in the world: a place at the camera, and the way from there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (DisplayName = "Match Convert Screen Location To World Space", Keywords = "deproject"))
	static bool MatchDeprojectScreenPositionToWorld(float ScreenX, float ScreenY, FVector& WorldLocation, FVector& WorldDirection) { return Input::DeprojectScreenPositionToWorld(ScreenX, ScreenY, WorldLocation, WorldDirection); }

	/** The pixel a place is seen at. False behind the camera. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (DisplayName = "Match Convert World Location To Screen Location", Keywords = "project"))
	static bool MatchProjectWorldLocationToScreen(FVector WorldLocation, FVector2D& ScreenLocation) { return Input::ProjectWorldLocationToScreen(WorldLocation, ScreenLocation); }

	/** The first of the match's collision under the player's pointer that blocks Channel. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (DisplayName = "Match Get Hit Result Under Cursor By Channel", Keywords = "mouse trace"))
	static bool MatchGetHitResultUnderCursor(FHitResult& HitResult, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Input::GetHitResultUnderCursor(Channel, false, HitResult); }

	/** The first of the match's collision at a pixel of the player's screen that blocks Channel. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (DisplayName = "Match Get Hit Result At Screen Position By Channel", Keywords = "trace"))
	static bool MatchGetHitResultAtScreenPosition(FVector2D ScreenPosition, FHitResult& HitResult, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Input::GetHitResultAtScreenPosition(ScreenPosition, Channel, false, HitResult); }

	/** Where the player's pointer is on their screen, in pixels. False with no pointer over the game. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (Keywords = "cursor"))
	static bool MatchGetMousePosition(float& LocationX, float& LocationY) { return Input::GetMousePosition(LocationX, LocationY); }

	/** Where a finger is on the player's screen, or last was, and whether it's down. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (Keywords = "finger"))
	static void MatchGetInputTouchState(ETouchIndex::Type FingerIndex, float& LocationX, float& LocationY, bool& bIsCurrentlyPressed) { Input::GetInputTouchState(FingerIndex, LocationX, LocationY, bIsCurrentlyPressed); }

	/** The first of the match's collision under a finger that's down, that blocks Channel. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (DisplayName = "Match Get Hit Result Under Finger By Channel", Keywords = "touch trace"))
	static bool MatchGetHitResultUnderFinger(ETouchIndex::Type FingerIndex, FHitResult& HitResult, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Input::GetHitResultUnderFinger(FingerIndex, Channel, false, HitResult); }

	/** How big the player's screen is, in pixels. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Input|Camera", meta = (Keywords = "screen"))
	static void MatchGetViewportSize(int32& SizeX, int32& SizeY) { Input::GetViewportSize(SizeX, SizeY); }
};
