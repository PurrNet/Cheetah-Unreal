#pragma once

#include "CoreMinimal.h"
#include "PurrAnimatorsShown.h"
#include "PurrLinksShown.h"
#include "PurrMatch.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "purr_unreal.h"

class ASimulatedActor;
class FObjectPropertyBase;
struct FPurrTimeline;
class UPurrBodyComponent;
class UPurrWheelComponent;
class USimulatedComponent;
namespace Purr { struct FWheelState; }

/**
 * The match's simulated Actors as Unreal's: one spawned for each entity of a simulated class (or the level's own, for
 * what the level put there), its UPROPERTYs and place the match's, destroyed as the entity goes. An Actor is written
 * where the match changed it, and otherwise not looked at (purr_unreal.h, "Showing classes").
 */
class FPurrMirror
{
public:
	/** The level's own simulated Actors, which show the entities made from them. */
	FPurrMirror(UWorld* InWorld, const FString& InFolder);
	~FPurrMirror();

	/** What of this frame is other than the last's, on its Actors. Place: an entity's, by its row. */
	void Update(const purr_unreal_api& Api, purr_unreal_match* Match, TFunctionRef<bool(uint32, FTransform&)> Place);

	/** The bytes of a UPROPERTY, as purr/embed.h's purr_embed_match_field takes them, and where they go. False: Why, or nothing where it isn't the match's. */
	using FGive = TFunctionRef<bool(uint32, uint32, const FPurrEntity&, TConstArrayView<uint8>)>;
	bool Give(const purr_unreal_api& InApi, purr_unreal_match* InMatch, UObject& Of, const FProperty& Property, FGive To, FString& Why);

#if WITH_EDITOR
	/** A Purr Body's or a Purr Wheel's settings as the match has them, for its Details. */
	void ShowSettings(const purr_unreal_api& InApi, purr_unreal_match* InMatch, UActorComponent& Of);
	/** Whether a change of it in Details does something. bChanges: this machine can change the match. */
	bool CanEdit(const UObject& Of, const FProperty& Property, bool bChanges) const;
#endif

	/** What the match came to so far, or came to where it's over, over Into. False where it has none: Why, where that isn't what this build's match comes to. */
	bool CopyResult(const purr_unreal_api& InApi, purr_unreal_match* InMatch, const UScriptStruct& Struct, void* Into, FString& Why);

	ASimulatedActor* Find(const FPurrEntity& Entity) const
	{
		const uint32* Slot = SlotOf.Find(Entity);
		return Slot ? Slots[*Slot].Actor.Get() : nullptr;
	}

	/** The entity an Actor shows, none for one the match hasn't. */
	FPurrEntity EntityOf(const AActor& Actor) const;

	/**
	 * What each of a class's Actors has of a UPROPERTY, its own or its component's (Part), or its Location, Rotation or Transform (Purr::FieldOfPlace), into an
	 * array of that: how many, in an order that is the same for each of its fields in a frame. INDEX_NONE where it can't: Why.
	 */
	int32 CopyAll(const purr_unreal_api& InApi, purr_unreal_match* InMatch, const UClass& Class, const UClass* Part, FName Field, const FArrayProperty& Into, void* To, TFunctionRef<bool(uint32, FTransform&)> Place, FString& Why);

	/** Sets a pointer of this machine's own to what shows that entity: null where none does, or it's of another class. */
	void PointAt(const FProperty& Property, void* To, const FPurrEntity& Entity);

	/** A streamed level Unreal has shown: the next Update finds the Actors of its scene among Shown. */
	void StreamShown(int32 Stream, const ULevel& Shown);
	/** A level Unreal has shown, which may be a Level Instance's: the next Update finds the match's Actors that are in one there. */
	void InstanceShown(const ULevel& Shown);
	/** The match has another scene of a level Unreal shows already: its Actors show that one's. Between Updates. */
	void StreamAgain(const purr_unreal_api& InApi, purr_unreal_match* InMatch, int32 Stream, const ULevel& Shown);
	/** Unreal let go of it: its scene's Actors wait for it again. */
	void StreamGone(int32 Stream);
	/** Another match begins in this level: its Actors show that one's. */
	void Again();

private:
	FString Folder; // The build's
	struct FStep // A UPROPERTY, and where the match's value has it
	{
		const FProperty* Property;
		purr_unreal_field Field;
	};
	struct FTag // One of the tags the match's code names, which every Actor there has a bool for
	{
		FName Name;
		purr_unreal_field Field;
	};
	struct FClass // A class's own UPROPERTYs, or a Blueprint's own variables. Its bases' are theirs
	{
		UClass* Class;
		uint32 Type;
		TArray<FStep> Steps;
		TArray<FTag> Tags; // ASimulatedActor's
		bool bHides = false; // A component some players may not be shown
		bool bPlays = false; // One with Timelines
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

	struct FTrackedWheel // An entity of its own, which its Actor's component of a name shows
	{
		TWeakObjectPtr<UPurrWheelComponent> Wheel; // None until its Actor's Blueprint has made it
		TWeakObjectPtr<ASimulatedActor> Car;
		uint64 Which = 0;
	};
	struct FCutNow // What a component does to the NavMesh, as the match has it
	{
		bool bOn = false, bAffects = true;
		TWeakObjectPtr<UClass> Area;
		bool operator==(const FCutNow& Other) const { return bOn == Other.bOn && bAffects == Other.bAffects && Area == Other.Area; }
	};
	struct FTrackedSwitch // A component simulated code moves, a collision component it turns off and on or sizes, or one that cuts the NavMesh, an entity of its own too
	{
		TWeakObjectPtr<ASimulatedActor> Car;
		TWeakObjectPtr<UActorComponent> Component; // None until its Actor's Blueprint has made it
		uint64 Which = 0;
		int32 Enabled = -1; // ECollisionEnabled, as the match has it. -1 where Unreal's own collision is off here
		TOptional<FVector3f> Size; // How big it is, as UPrimitiveComponent of the match has it, where its code sizes one
		TOptional<FTransform3f> At; // Where it is on what it's attached to, where its code moves one: never its Actor's root
		bool bMoves = true; // To where the match has it, once each time that's another: what this machine does with it between is its own
		TOptional<FCutNow> Cut;
		TOptional<FVector3f> Failsafe; // A Nav Modifier's, with
		bool bTall = true;             // ...its bIncludeAgentHeight
		bool bCuts = true;             // Any of these is another, as bMoves
		bool Show();        // False where its Actor hasn't it yet
	};
	struct FWheelStep // A value of a row, and where Purr::FWheelState has it
	{
		uint32 From, To, Size;
	};
	struct FLate // A pointer to a wheel its Actor's Blueprint is about to make, or to a Timeline that is to show Plays
	{
		const FObjectPropertyBase* Property;
		void* To;
		TWeakObjectPtr<ASimulatedActor> Car;
		uint64 Which = 0;
		TSharedPtr<FPurrTimeline> Plays;
	};

	// Purr Bodies and Purr Wheels in Details (PurrInspect.cpp)
	bool GiveBody(const UPurrBodyComponent& Body, const FPurrEntity& Entity, const FProperty& Property, FGive To, FString& Why);
	bool GiveWheel(UPurrWheelComponent& Wheel, const FProperty& Property, FGive To, FString& Why);
	bool Took(bool bTaken, FString& Why) const;

	void Learn(const purr_unreal_api& Api, purr_unreal_match* Match);
	void LearnTags(FClass& Class, TConstArrayView<FString> Lines) const;
	void LearnWheels();
	void LearnSwitches(TConstArrayView<FString> Lines);
	static void ReadWheel(Purr::FWheelState& To, const uint8* From, const TArray<FWheelStep>& Steps);
	static void Point(const TArray<FLate>& At);
	const FTrackedWheel* WheelOf(const FPurrEntity& Entity) const;
	void Replaced(const TMap<UObject*, UObject*>& By);
	void ActorLeft(AActor* Actor);
	void LetGo();
	void LearnCommands(TConstArrayView<FString> Lines) const;
	bool IsIdle(const UClass* Class);
	int32 ShownBy(const ASimulatedActor* Actor) const;
	void Quiet(ASimulatedActor* Actor);
	TArray<FStep> StepsOf(const UStruct* Type, uint32 Id) const;
	bool Write(const FProperty* Property, const void* From, uint8* To, uint32 Size, uint32 ElementSize, TArray<TArray<uint8>>& Entries, uint32 KeySize = 0);
	void Copy(const FProperty* Property, void* To, const uint8* From, uint32 Size, uint32 ElementSize, uint32 KeySize = 0);
	ASimulatedActor* PointsAt(const FPurrEntity& Entity) const;
	void Hear(purr_unreal_match* From, TArray<FCall>& Calls);
	TSharedPtr<FStructOnScope> Hand(UFunction* Function, const TArray<FStep>& Takes, const purr_unreal_event& Event);
	const TArray<FStep>& StepsOfStruct(const UScriptStruct* Struct);

	// What this machine isn't shown (PurrUnseen.cpp)
	void LearnHides(TConstArrayView<FString> Lines);
	static void Unshow(const FClass& Class, USimulatedComponent* Part);
	static void Rest(ASimulatedActor* Actor, bool bRest);

	// The level's Actors whose class isn't simulated that the match has, as simulated code points at them (PurrPlains.cpp)
	struct FPlainLine // One the build has, and where it's found
	{
		int32 Stream;      // The streamed level that has it, 0 or Purr::Instances
		uint64 Which, By;  // Its key, and that of the simulated Actor that points at it: 0 where none does
		FName Name, ByName;
		FString Level;     // The level the build read it in
		FVector At = FVector::ZeroVector; // Purr::PlainPlace, of one that no simulated Actor points at
	};
	struct FPlain // What shows an entity, by slot
	{
		TWeakObjectPtr<AActor> Actor;
		FPurrEntity Entity;
	};
	struct FHome // Where a simulated Actor of a level is, and its name there
	{
		TWeakObjectPtr<ULevel> Level;
		FName Name;
	};
	struct FHidden // ...and one this machine isn't shown, as it was
	{
		bool bHidden, bCollides, bTicks;
	};
	void LearnPlains(TConstArrayView<FString> Lines);
	void Home(int32 Stream, const ASimulatedActor& Actor);
	AActor* PlainOf(const FPlainLine& Line) const;
	AActor* PlainNear(const FPlainLine& Line) const;
	AActor* PlainAt(uint32 Slot) const { return Plains.IsValidIndex(int32(Slot)) ? Plains[Slot].Actor.Get() : nullptr; }
	AActor* PlainAt(const FPurrEntity& Entity) const;
	AActor* StoodAt(uint32 Slot) const; // Either kind
	bool IsPlain(const AActor* Actor) const { return Actor && Plains.ContainsByPredicate([Actor](const FPlain& One) { return One.Actor == Actor; }); }
	bool PlainCame(uint32 Slot, const purr_unreal_shown& One);
	bool IsHere(const FPlainLine& Line) const;
	void ShowTags(const FClass& Class, AActor& Actor, const uint8* Row, uint32 Whole);
	void PlainsLeft(TArray<TWeakObjectPtr<AActor>>& Gone);
	void HidePlain(AActor* Actor, bool bHide);
	bool PutOn(AActor* Actor, AActor* On, const FTransform& At) const;
	TArray<FPlainLine> PlainLines;
	TArray<FPlain> Plains;
	TMap<TWeakObjectPtr<AActor>, FHidden> HiddenPlains;
	TMap<TPair<int32, uint64>, FHome> Homes; // The level each simulated Actor of one came in, by its key there
	TMap<int32, TWeakObjectPtr<const ULevel>> StreamLevels; // Each streamed level Unreal shows, by its number
	uint32 PlainType = PURR_UNREAL_NONE, PlainClass = 0;      // PurrPlainActor, and which of those followed it is
	purr_unreal_field PlainWhich = {}, PlainStream = {};

	FPurrAnimators Animators;
	FPurrLinksShown Links;

	const purr_unreal_api* Api = nullptr;      // While Update runs
	purr_unreal_match* Match = nullptr;
	TWeakObjectPtr<UWorld> World;
	uint64 Build = 0;                          // What Classes and Structs were learnt of
	bool bReplaced = false;                    // A Blueprint was compiled or C++ patched since, so its UPROPERTYs are others
	FDelegateHandle Replacing, Leaving;
	TArray<FClass> Classes;                    // A base before what derives from it
	TArray<FClass> Locals;                     // ...and the `local` fields of a component of a .purr file, which are a type of their own in the match
	TArray<TStrongObjectPtr<UClass>> Prefabs;  // The class each of the match's is, null for one that is none's
	TArray<FHeard> Handlers;                   // As the build lists them, a base's first
	TArray<FShown> ViewCalls;
	TMap<const UScriptStruct*, TArray<FStep>> Structs;
	FString Result;                            // The struct that says what the match came to, empty where none does
	TMap<FString, FString> Owned;              // Our types that are a package's in the match, and "Type.Property": by its names
	TSet<FString> Idle;                        // The C++ classes that have no Tick
	TMap<const UClass*, bool> Idles;           // IsIdle, of those asked
	TMap<uint64, TWeakObjectPtr<ASimulatedActor>> Level; // Those no entity has claimed yet
	// Each streamed level Unreal shows, by its number, and its Actors no entity has claimed yet. One it doesn't show
	// keeps its scene's Actors waiting
	TMap<int32, TMap<uint64, TWeakObjectPtr<ASimulatedActor>>> Streams;
	bool bUnclaimed = true; // Some may be left in these that nothing has looked at
	enum : int32 { Spawned = -2, Placed = -1 };
	struct FSlot // What shows an entity, by the number the bridge gave it for as long as it's there
	{
		TWeakObjectPtr<ASimulatedActor> Actor;
		bool bNew = false; // Still spawning: what its Blueprint gives it isn't there yet
		bool bGoes = false;
		int32 From = Spawned; // The streamed level that has it, or one of these
		uint64 Key = 0;       // Its own there
	};
	TArray<FSlot> Slots;
	TArray<TWeakObjectPtr<ASimulatedActor>> Stale; // Those the match before this one spawned, which go with the next Update
	TMap<FPurrEntity, uint32> SlotOf;
	// What this machine's own code destroyed of what the match shows (a Tick, an effect that takes the Actor with it): the
	// match still has it, so another Actor is made
	TMap<FPurrEntity, uint32> Struck;
	TSet<FPurrEntity> Remade; // Those in the next `came`, whose level doesn't bring them
	TArray<FTrackedWheel> Wheels;                // By slot too, for a slot that's a wheel's
	TMap<FPurrEntity, FTrackedWheel> Coming;     // Of this frame, those whose Actors haven't their components yet
	uint32 WheelType = PURR_UNREAL_NONE, MarkType = PURR_UNREAL_NONE; // Box3D.Wheel, and which of its Actor's it is
	uint32 WhichAt = 0;
	TArray<FTrackedSwitch> Switches;             // By slot, for a slot that's one's
	uint32 SwitchClass = 0;                      // Which of those followed they are
	uint32 SwitchType = PURR_UNREAL_NONE;        // None where the code turns none, or Unreal's collision is off here
	uint32 PlaceType = PURR_UNREAL_NONE;         // None where the code moves none. Else each of SwitchType has it too
	purr_unreal_field SwitchWhich = {}, SwitchEnabled = {}, SwitchSize = {}; // The last of no size where no code sizes one
	purr_unreal_field PlaceWhich = {}, PlaceAt = {}, PlaceTurn = {}, PlaceScale = {}, PlaceKept = {};
	void ReadSwitch(FTrackedSwitch& To, const uint8* From) const;
	void ReadPlace(FTrackedSwitch& To, const uint8* From) const;
	uint32 ModifierClass = 0;                    // Which of those followed the Nav Modifiers are
	uint32 ModifierType = PURR_UNREAL_NONE, CutType = PURR_UNREAL_NONE; // None where nothing the code names cuts the NavMesh
	purr_unreal_field ModifierWhich = {}, ModifierExtent = {}, ModifierTall = {}, CutOn = {}, CutAffects = {}, CutArea = {};
	bool bObstacles = false;                     // Something in the match may cut the NavMesh, whether code names it or not
	bool bLinks = false;                         // ...or goes over from one part of it to another
	TMap<int32, TStrongObjectPtr<UClass>> Areas; // The match's number of an area's class (PurrNavBake.cpp)
	void ReadModifier(FTrackedSwitch& To, const uint8* From) const;
	void ReadCut(FTrackedSwitch& To, const uint8* From) const;
	TArray<FWheelStep> WheelSteps, MarkSteps;
	TArray<FLate>* Late = nullptr;               // Where Copy says them, of what stays where it is
	bool bHides = false;         // Simulated code hides something, so a level's Actor with no entity may have one yet
	uint32 DestroyedEvent = 0;
	TSet<FPurrEntity> Destroyed; // In this frame, by what the match says
};
