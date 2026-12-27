#pragma once

#include "CoreMinimal.h"
#include "PurrGround.h"

class FPreviewScene;
class FPurrAnimBake;
class FPurrWhole;
class UBodySetup;
class UPrimitiveComponent;
class USceneComponent;
class UStaticMesh;

/** The level's collision as the match's: each simulated Actor's body and shapes, and the scenery they meet. */
class FPurrBodies
{
public:
	FPurrBodies();
	~FPurrBodies();

	/** A wheel, a constraint or a collision component simulated code names, of an Actor's: a child of its Actor's entity in the match, as a prefab has one. */
	struct FChild
	{
		const USceneComponent* Is = nullptr;
		FString Name; // The child's
		FString Text; // `entity PurrWheel0 { ... }`
	};

	/** Whether a simulated Actor of the level has a UPurrBodyComponent or a UPurrWheelComponent, on its class or added to it alone. */
	static bool Any(UWorld* Level);
	static bool Any(const UClass* Class);
	/** Whether physics alone moves it in the match, so that it's attached to nothing there, as in Unreal. */
	static bool Simulates(const AActor* Actor);
	/** The channels that are kinds of object, a bit each: Unreal's six and the project's own, and not those only a trace asks on. */
	static int64 Objects();

	/** Simulated code hears Touched or Parted, so one that stops some kinds of object says what else comes into it. */
	bool bTouches = false;

	/** Whether simulated code traces on a channel that is a kind of object, so one that is Query Only says which kinds it blocks
	 *  (compiler/unreal/traces.inc, UnrealAnswersTo). */
	bool bKinds = false;

	/** Simulated code spawns a class at a scale it gives, which its shapes are sized by (Box3D.MadeAt). */
	bool bScales = false;

	/** ...or gives one of the match another, which every Actor's shapes go by from then on (Box3D.FollowsScale). */
	bool bResizes = false;

	/** Simulated code sizes a collision component or moves it on its Actor, so each it names says its size and its place
	 *  (compiler/unreal/colliders.inc, UnrealSized). */
	bool bSizes = false;

	/** Where so, those attached to one of Named too, whose shapes go where it does. Called before Of, once Named is filled. */
	void NameUnder();

	/** What the match's C++ calls a collision component's class: one whose size it knows by its own name, and any other a UPrimitiveComponent. */
	static const TCHAR* TypeOf(const UClass* Class);

	/** The classes whose code gives a body its shape in the match, by UPurrBodyComponent::SetMesh, as Purr::CodeName has them. */
	TSet<FString> Meshes;

	/** The classes whose bodies code changes what they meet, by SetCollisionResponseToChannel and the two like it (compiler/unreal/filters.inc). */
	TSet<FString> Changed;

	/** The classes whose code centers a body's weight, by UPurrBodyComponent::SetCenterOfMass. */
	TSet<FString> Centers;

	/** Whether one of those asked for so far has its weight centered elsewhere than its shapes put it, by code or in its Details. */
	bool bCentered = false;

	/** Simulated code holds Physics Constraints, so each of an Actor's is one of its children (PurrJoints.h). */
	bool bConstraints = false;

	/** Of the Actor asked for next, the collision components its UPROPERTYs hold that simulated code names: each is one of its
	 *  children, and is turned off and on by itself (compiler/unreal/colliders.inc). Filled before Of. */
	TSet<const UPrimitiveComponent*> Named;

	/** Who has the poses an Actor's hit shapes go by, null where the match has none. Each Actor is given to it before Of. */
	const FPurrAnimBake* Animators = nullptr;

	/** Whether one of those asked for so far keeps its past for Match::Rewind (UPurrBodyComponent::bRewind). */
	bool bRewinds = false;

	/** `Box3D.Body { ... }`, `Box3D.Box { ... }` and the rest of an Actor, where it stands, and its wheels and constraints. Empty where it has none. */
	TArray<FString> Of(const AActor* Actor, TArray<FChild>& Children);
	/** An Actor of a class, there until the next one is made: a Blueprint's components are only in one. */
	const AActor* Make(const UClass* Class);
	/** A Spawn a line for what the level has of collision that isn't a simulated Actor's. */
	FString Scenery(UWorld* Level, const FPurrWhole& Whole);
	/** Whether the scenery that a World Partition's Actor is was read before, by its package, and nothing it was read from changed since. */
	PURREDITOR_API static bool Knows(FName Package);
	/** What was read of these is read again, and all of it where the project's collision presets changed. */
	static void Forget(const TSet<FName>& Packages);
	/** Whether the match has a component's collision, a simulated Actor's or scenery's, and what it leaves out, with what to do. */
	static bool Takes(const UPrimitiveComponent* Part, bool bScenery, TArray<FString>& Left);
	/** The shapes past an entity's first of a kind, each an entity of its own. After everything else is asked for. */
	FString Parts() const;

	/** The triangles and heights of the level's own collision, a file each: `meshes/UnrealTerrain_12ab.terrain`. */
	mutable TMap<FString, TArray<uint8>> Files;
	/** `asset List<byte> UnrealTerrain_12ab = "meshes/UnrealTerrain_12ab.terrain";`, a line for each of those. */
	FString Assets() const;

private:
	TSet<const UPrimitiveComponent*> Carried; // Those of Named that no code names (NameUnder), so one with no shape is nothing to warn of
	FString Asset(const TCHAR* Kind, const TCHAR* Ending, TArray<uint8>&& Bytes) const;
	/** A mesh's, as an asset's name; empty where the match can't have them. */
	FString Triangles(UStaticMesh* Model) const;
	mutable TMap<const UStaticMesh*, FString> Meshed; // Its answers
	struct FShape
	{
		const TCHAR* Kind = TEXT("");
		FString Fields;
		int64 Category = 1, Mask = -1;
		FString Beside; // Another component there
		FString Rides;  // ...that says which bone it goes with
		bool bNamed = false; // Its component is turned off and on by itself
		int64 Asks = 0; // The kinds of object it blocks where it's Query Only, said where bKinds
	};
	/** What an Actor of the level that isn't simulated is to the match, and those a Level Instance holds. */
	struct FScenery
	{
		struct FBody
		{
			FString Path; // Its component's
			FString Name; // ...and its Actor's and its own, as the Outliner has them
			FTransform At;
			TArray<FShape> Shapes;
		};
		TArray<FBody> Bodies;
		TArray<FPurrGroundPart> Grounds;
		TArray<FString> Said;  // What's left out of it, and why
		TSet<FString> Uses;    // Of Files
		TSet<FName> From;      // The packages it was read from: its meshes', its Blueprint's
		bool bWhole = true;    // Nothing else is asked of it, so it needn't be loaded for it to be known
	};
	void Read(AActor* Actor, FScenery& Out);
	/** Says it, and once more each time what's being read is written. */
	void Warn(const FString& What) const;
	/** Says that the match passes through it, or tells who asked by Takes. */
	void Passes(const UPrimitiveComponent* From, const FString& Why, bool bError = false) const;
	TArray<FString>* Notes = nullptr; // Takes'
	void Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out, bool bStatic) const;
	/** Of a body of it. Bone: the match's number of the one it goes with, where an animator plays that. */
	void Shapes(const UPrimitiveComponent* From, UBodySetup* Setup, const FTransform& At, const FTransform& In, int32 Bone, TArray<FShape>& Out, bool bStatic) const;
	void Put(const TArray<FShape>& Shapes, TArray<FString>& Out);
	/** Whether its class is one of those, or a component's of it. */
	static bool IsOf(const AActor* Actor, const TSet<FString>& Classes);
	/** Of its components that are Named, each a child, in the order of their names. */
	void Switches(const AActor* Actor, TArray<FChild>& Out) const;
	static void Roll(const AActor* Actor, bool bBody, int64 Category, TArray<FChild>& Out);

	/** What each Actor of a World Partition was, by its package, while the editor has it unloaded, and the files of those. */
	static TMap<FName, FScenery> Known;
	static TMap<FString, TArray<uint8>> KnownFiles;

	FScenery* Reading = nullptr;
	TArray<FString> More;
	TSet<int32> InLevel, Spawned; // Of More: which the level's Actors have, and which those spawned at a scale do
	bool bMaking = false;         // The Actor being written is Make's
	FString Follows;              // What a Part of the Actor being written goes by its scale with
	bool bStill = false;          // The Actor being written has no Purr Body, so it stands where it's put and may be a mesh's triangles
	mutable bool bPassed = false; // ...and one of its meshes has none the match may have, which was said
	bool bShaped = false;         // ...and is of Meshes
	bool bWalks = false;          // ...and has a Purr Character Movement, which walks by the capsule on its entity
	bool bOpen = false;           // ...and is of Changed: each shape is there and says how it answers, whatever it answers now
	TUniquePtr<FPreviewScene> Scene;
	TWeakObjectPtr<AActor> Sample; // The one Make made last
};
