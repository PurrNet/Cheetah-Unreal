#pragma once

#include "CoreMinimal.h"
#include "PurrMatch.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "purr_unreal.h"

class ASimulatedActor;
class FObjectPropertyBase;
class UPurrWheelComponent;
namespace Purr { struct FWheelState; }

/**
 * The match's simulated Actors as Unreal's: one spawned for each entity of a simulated class (or the level's own, for
 * what the level put there), its UPROPERTYs and place the match's each frame, destroyed as the entity goes.
 */
class FPurrMirror
{
public:
	/** The level's own simulated Actors, which show the entities made from them. */
	FPurrMirror(UWorld* InWorld, const FString& InFolder);
	~FPurrMirror();

	/** Whether this frame's entities show anything. Place: an entity's, by its row. */
	void Update(const purr_unreal_api& Api, purr_unreal_match* Match, TFunctionRef<bool(const FPurrEntity&)> IsLive,
		TFunctionRef<bool(uint32, FTransform&)> Place);

	/** The bytes of a UPROPERTY, as purr/embed.h's purr_embed_match_field takes them, and where they go. False: Why, or nothing where it isn't the match's. */
	bool Give(const purr_unreal_api& InApi, const purr_unreal_match* InMatch, const UObject& Of, const FProperty& Property, TFunctionRef<bool(uint32, uint32, const FPurrEntity&, TConstArrayView<uint8>)> To, FString& Why);

	ASimulatedActor* Find(const FPurrEntity& Entity) const { return Actors.FindRef(Entity).Actor.Get(); }

	/** A streamed level Unreal has shown: the next Update finds the Actors of its scene among Shown (notes/unreal/scene-loads.md). */
	void StreamShown(int32 Stream, const ULevel& Shown);
	/** Unreal let go of it: its scene's Actors wait for it again. */
	void StreamGone(int32 Stream) { Streams.Remove(Stream); }

private:
	FString Folder; // The build's
	struct FStep // A UPROPERTY, and where the match's value has it
	{
		const FProperty* Property;
		purr_unreal_field Field;
	};
	struct FClass // A class's own UPROPERTYs, or a Blueprint's own variables. Its bases' are theirs
	{
		UClass* Class;
		uint32 Type;
		TArray<FStep> Steps;
	};

	struct FHeard // A UFUNCTION that hears an event on this machine: ON(Damage, Local), ON_CHANGED(Hp, Local)
	{
		UClass* Class;
		UFunction* Function;
		uint32 Event;
		bool bVerified, bOwned;
		TArray<FStep> Takes; // What a field was, then what it is, where it hears one change. Else it takes the event itself
	};
	struct FShown // A UFUNCTION simulated code calls, which this machine plays: VIEW_CALL()
	{
		UClass* Class;
		UFunction* Function;
		uint32 Event;
		bool bVerified, bStatic;
		purr_unreal_field Self; // Where the event has the entity it was called on
		TArray<FStep> Takes;    // Each parameter, and where the event has its value
	};
	struct FCall
	{
		TWeakObjectPtr<ASimulatedActor> Actor;
		UClass* Class; // That hears it: the Actor's, or a component's of it
		UFunction* Function;
		TSharedPtr<FStructOnScope> Given;
		bool bStatic = false; // A static VIEW_CALL, which no Actor plays: the class does
	};

	struct FTrackedWheel // An entity of its own, which its Actor's component of a name shows (notes/unreal/wheels.md)
	{
		TWeakObjectPtr<UPurrWheelComponent> Wheel; // None until its Actor's Blueprint has made it
		TWeakObjectPtr<ASimulatedActor> Car;
		uint64 Which = 0;
		bool bSeen = false;
	};
	struct FWheelStep // A value of a row, and where Purr::FWheelState has it
	{
		uint32 From, To, Size;
	};
	struct FLate // A pointer to a wheel its Actor's Blueprint is about to make
	{
		const FObjectPropertyBase* Property;
		void* To;
		TWeakObjectPtr<ASimulatedActor> Car;
		uint64 Which;
	};

	void Learn(const purr_unreal_api& Api, const purr_unreal_match* Match);
	void LearnWheels();
	static void ReadWheel(Purr::FWheelState& To, const uint8* From, const TArray<FWheelStep>& Steps);
	static void Point(const TArray<FLate>& At);
	void Replaced(const TMap<UObject*, UObject*>& By);
	void LearnCommands(TConstArrayView<FString> Lines) const;
	TArray<FStep> StepsOf(const UStruct* Type, uint32 Id) const;
	bool Write(const FProperty* Property, const void* From, uint8* To, uint32 Size, uint32 ElementSize, TArray<TArray<uint8>>& Entries, uint32 KeySize = 0);
	void Copy(const FProperty* Property, void* To, const uint8* From, uint32 Size, uint32 ElementSize, uint32 KeySize = 0);
	ASimulatedActor* PointsAt(const FPurrEntity& Entity) const;
	void Hear(purr_unreal_match* From, TArray<FCall>& Calls);
	TSharedPtr<FStructOnScope> Hand(UFunction* Function, const TArray<FStep>& Takes, const purr_unreal_event& Event);
	const TArray<FStep>& StepsOfStruct(const UScriptStruct* Struct);

	// What this machine isn't shown (PurrUnseen.cpp)
	struct FHides // A component some players may not be shown, and the Actors this machine last had one of
	{
		UClass* Class;
		uint32 Type;
		TArray<const FProperty*> Has;
		TSet<FPurrEntity> Of;
	};
	void LearnHides(TConstArrayView<FString> Lines);
	void LookForHidden(TConstArrayView<FPurrEntity> Fresh);
	/** The components of a new Actor's that this machine isn't shown, marked as it gets them. */
	TArray<UClass*> LackedBy(const FPurrEntity& Entity) const;
	static void Rest(ASimulatedActor* Actor, bool bRest);

	const purr_unreal_api* Api = nullptr;      // While Update runs
	const purr_unreal_match* Match = nullptr;
	TWeakObjectPtr<UWorld> World;
	uint64 Build = 0;                          // What Classes and Structs were learnt of
	bool bReplaced = false;                    // A Blueprint was compiled or C++ patched since, so its UPROPERTYs are others
	FDelegateHandle Replacing;
	TArray<FClass> Classes;                    // A base before what derives from it
	TArray<TStrongObjectPtr<UClass>> Prefabs;  // The class each of the match's is, null for one that is none's
	TArray<FHeard> Handlers;                   // As the build lists them, a base's first
	TArray<FShown> ViewCalls;
	TMap<const UScriptStruct*, TArray<FStep>> Structs;
	TMap<FString, FString> Owned;              // Our types that are a package's in the match, and "Type.Property": by its names
	TMap<uint64, TWeakObjectPtr<ASimulatedActor>> Level; // Those no entity has claimed yet
	// Each streamed level Unreal shows, by its number, and its Actors no entity has claimed yet. One it doesn't show
	// keeps its scene's Actors waiting
	TMap<int32, TMap<uint64, TWeakObjectPtr<ASimulatedActor>>> Streams;
	struct FTrackedActor
	{
		TWeakObjectPtr<ASimulatedActor> Actor;
		bool bSeen = false;
		int32 From = Spawned; // The streamed level that has it, or one of these
		uint64 Key = 0;       // Its own there
	};
	enum : int32 { Spawned = -2, Placed = -1 };
	TMap<FPurrEntity, FTrackedActor> Actors;
	TMap<FPurrEntity, FTrackedWheel> Wheels;
	uint32 WheelType = PURR_UNREAL_NONE, MarkType = PURR_UNREAL_NONE; // Box3D.Wheel, and which of its Actor's it is
	uint32 WhichAt = 0;
	TArray<FWheelStep> WheelSteps, MarkSteps;
	TArray<FLate>* Late = nullptr;             // Where Copy says them, of what stays where it is
	const TFunctionRef<bool(const FPurrEntity&)>* Live = nullptr; // While values are written: which entities the match still has
	bool bHides = false;                // Simulated code hides something, so a level's Actor with no entity may have one yet
	bool bLookAgain = false;
	uint32 DestroyedEvent = 0;
	TArray<FHides> Hides;
	TSet<FPurrEntity> Destroyed;        // In this frame, by what the match says
	TArray<int32> SlotOf; // Packet row to this frame's compact Actor list. Clear only the entries used.
};
