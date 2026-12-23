#pragma once

#include "CoreMinimal.h"

class FPreviewScene;
class UPrimitiveComponent;
class UPurrWheelComponent;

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
	/** The channels that are kinds of object, a bit each: Unreal's six and the project's own, and not those only a trace asks on. */
	static int64 Objects();

	/** Simulated code hears Touched or Parted, so one that stops some kinds of object says what else comes into it. */
	bool bTouches = false;

	/** Simulated code spawns a class at a scale it gives, which its shapes are sized by (UnrealMadeAt). */
	bool bScales = false;

	/** The classes whose code gives a body its shape in the match, by UPurrBodyComponent::SetMesh, as Purr::CodeName has them. */
	TSet<FString> Meshes;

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

private:
	struct FShape
	{
		const TCHAR* Kind = TEXT("");
		FString Fields;
		int64 Category = 1, Mask = -1;
		FString Beside; // Another component there
	};
	void Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out, bool bStatic) const;
	void Put(const TArray<FShape>& Shapes, TArray<FString>& Out);
	bool Shaped(const AActor* Actor) const;
	static void Roll(const AActor* Actor, bool bBody, int64 Category, TArray<FWheel>& Out);

	TArray<FString> More;
	TSet<int32> InLevel, Spawned; // Of More: which the level's Actors have, and which those spawned at a scale do
	bool bMaking = false;         // The Actor being written is Make's
	TUniquePtr<FPreviewScene> Scene;
	TWeakObjectPtr<AActor> Sample; // The one Make made last
};
