#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Simulated.h"
#include "PurrNodes.generated.h"

// `Match::` and `Input::` as Blueprint nodes, for graphs that begin at a simulated event. The editor writes those graphs
// as simulated C++ (PurrBlueprints.cpp), so none of these runs: called from another graph, each says so.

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

	/** Ends the match for everyone, at this tick's end. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static void MatchFinish() { Match::Finish(); }

	/** A whole number from Min to Max, both included, the same on every machine. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static int32 MatchRandomInteger(int32 Min, int32 Max) { return Match::RandRange(Min, Max); }

	/** The same on every machine. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match")
	static float MatchRandomFloat(float Min = 0, float Max = 1) { return Match::FRandRange(Min, Max); }

	/** The first of the match's collision from Start to End that blocks Channel. Break Hit for where, and whose it is. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DefaultToSelf = "Ignore"))
	static bool MatchLineTrace(FVector Start, FVector End, AActor* Ignore, FHitResult& Hit, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::LineTrace(Hit, Start, End, Ignore, Channel); }

	/** ...of a ball that goes there. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DefaultToSelf = "Ignore"))
	static bool MatchSphereTrace(FVector Start, FVector End, float Radius, AActor* Ignore, FHitResult& Hit, TEnumAsByte<ECollisionChannel> Channel = ECC_Visibility) { return Match::SphereTrace(Hit, Start, End, Radius, Ignore, Channel); }

	/** The match's Actors of a class whose collision a ball there meets, one that only overlaps too, and whether there's any. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DefaultToSelf = "Ignore", DeterminesOutputType = "Class", DynamicOutputParam = "Found"))
	static bool MatchSphereOverlapActors(FVector Location, float Radius, TSubclassOf<ASimulatedActor> Class, AActor* Ignore, TArray<ASimulatedActor*>& Found) { return Match::SphereOverlapActors(Found, Location, Radius, Ignore); }

	/** ...a box along the world's axes meets. Extent is half its size. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DefaultToSelf = "Ignore", DeterminesOutputType = "Class", DynamicOutputParam = "Found"))
	static bool MatchBoxOverlapActors(FVector Location, FVector Extent, TSubclassOf<ASimulatedActor> Class, AActor* Ignore, TArray<ASimulatedActor*>& Found) { return Match::BoxOverlapActors(Found, Location, Extent, Ignore); }

	/** Puts an Actor in the match, at this tick's end. The nodes right after it can set its variables. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DeterminesOutputType = "Class"))
	static ASimulatedActor* MatchSpawn(TSubclassOf<ASimulatedActor> Class, FVector Location, FRotator Rotation) { return Match::Spawn(Class, Location, Rotation); }

	/** Says an event to every Actor that hears it. Wire a Make node of a USTRUCT that derives from FMatchEvent. */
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

	/** Keeps an Actor in the match when Open Level opens another level, this Blueprint's own with nothing wired to it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Match", meta = (DefaultToSelf = "Actor"))
	static void MatchKeep(ASimulatedActor* Actor) { Match::Keep(Actor); }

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
	 * What this machine's player does, from now until the next call. Wire a C++ struct that derives from FMatchInput, in Event Tick
	 * or where it's known. The match reads it from its Simulated Tick node, which is listed with the struct's name.
	 */
	UFUNCTION(BlueprintCallable, CustomThunk, Category = "Cheetah|Input", meta = (CustomStructureParam = "Input", WorldContext = "WorldContextObject"))
	static void SetInput(const UObject* WorldContextObject, const int32& Input) { checkNoEntry(); }
	DECLARE_FUNCTION(execSetInput);

	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchIsKeyDown(FKey Key) { return Input::IsKeyDown(Key); }

	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchWasKeyJustPressed(FKey Key) { return Input::WasKeyJustPressed(Key); }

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

	UFUNCTION(BlueprintPure, Category = "Cheetah|Input")
	static bool MatchActionStarted(const UInputAction* Action) { return Input::Started(Action); }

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
};
