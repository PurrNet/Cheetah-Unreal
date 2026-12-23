#pragma once

#include "CoreMinimal.h"

class FPreviewScene;
class FPurrAnimBake;
class UBodySetup;
class UPrimitiveComponent;
class UPurrWheelComponent;
class UStaticMesh;

/** The level's collision as the match's: each simulated Actor's body and shapes, and the scenery they meet. */
class FPurrBodies
{
public:
	FPurrBodies();
	~FPurrBodies();

	/** A wheel of an Actor's: a child of its Actor's entity in the match, as a prefab has one. */
	struct FWheel
	{
		const UPurrWheelComponent* Is = nullptr;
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

	/** Simulated code spawns a class at a scale it gives, which its shapes are sized by (UnrealMadeAt). */
	bool bScales = false;

	/** The classes whose code gives a body its shape in the match, by UPurrBodyComponent::SetMesh, as Purr::CodeName has them. */
	TSet<FString> Meshes;

	/** The classes whose bodies code changes what they meet, by SetCollisionResponseToChannel and the two like it (compiler/unreal/filters.inc). */
	TSet<FString> Changed;

	/** Who has the poses an Actor's hit shapes go by, null where the match has none. Each Actor is given to it before Of. */
	const FPurrAnimBake* Animators = nullptr;

	/** Whether one of those asked for so far keeps its past for Match::Rewind (UPurrBodyComponent::bRewind). */
	bool bRewinds = false;

	/** `Box3D.Body { ... }`, `Box3D.Box { ... }` and the rest of an Actor, where it stands, and its wheels. Empty where it has none. */
	TArray<FString> Of(const AActor* Actor, TArray<FWheel>& Wheels);
	/** An Actor of a class, there until the next one is made: a Blueprint's components are only in one. */
	const AActor* Make(const UClass* Class);
	/** A Spawn a line for what the level has of collision that isn't a simulated Actor's. */
	FString Scenery(UWorld* Level);
	/** The shapes past an entity's first of a kind, each an entity of its own. After everything else is asked for. */
	FString Parts() const;
	/** The big meshes and Landscapes it names, each a file beside the text, which Parts declares. Said as those are asked for. */
	mutable TMap<FString, TArray<uint8>> Files;

private:
	struct FShape
	{
		const TCHAR* Kind = TEXT("");
		FString Fields;
		int64 Category = 1, Mask = -1;
		FString Beside; // Another component there
		FString Rides;  // ...that says which bone it goes with
	};
	void Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out, bool bStatic) const;
	/** Of a body of it. Bone: the match's number of the one it goes with, where an animator plays that. */
	void Shapes(const UPrimitiveComponent* From, UBodySetup* Setup, const FTransform& At, const FTransform& In, int32 Bone, TArray<FShape>& Out, bool bStatic) const;
	/** The name of a file of these bytes, which it keeps. */
	FString File(const TCHAR* Called, TArray<uint8>&& Bytes, const TCHAR* Kind) const;
	/** A mesh's triangles as a MeshCollider's fields, worked out once however many places have it; empty where it has none the match can. */
	FString Triangles(UStaticMesh* Model) const;
	void Put(const TArray<FShape>& Shapes, TArray<FString>& Out);
	/** Whether its class is one of those, or a component's of it. */
	static bool IsOf(const AActor* Actor, const TSet<FString>& Classes);
	static void Roll(const AActor* Actor, bool bBody, int64 Category, TArray<FWheel>& Out);

	mutable TMap<const UStaticMesh*, FString> Meshed; // Triangles' answers
	TArray<FString> More;
	TSet<int32> InLevel, Spawned; // Of More: which the level's Actors have, and which those spawned at a scale do
	bool bMaking = false;         // The Actor being written is Make's
	bool bOpen = false;           // ...and is of Changed: each shape is there and says how it answers, whatever it answers now
	TUniquePtr<FPreviewScene> Scene;
	TWeakObjectPtr<AActor> Sample; // The one Make made last
};
