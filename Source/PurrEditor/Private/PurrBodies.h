#pragma once

#include "CoreMinimal.h"

class FPreviewScene;
class UPrimitiveComponent;

/** The level's collision as the match's: each simulated Actor's body and shapes, and the scenery they meet. */
class FPurrBodies
{
public:
	FPurrBodies();
	~FPurrBodies();

	/** Whether a simulated Actor of the level has a UPurrBodyComponent, on its class or added to it alone. */
	static bool Any(UWorld* Level);

	/** `Box3D.Body { ... }`, `Box3D.Box { ... }` and the rest of an Actor, where it stands. Empty where it has none. */
	TArray<FString> Of(const AActor* Actor);
	/** ...and of one a class makes: a Blueprint's components are only in an Actor of it. */
	TArray<FString> Of(const UClass* Class);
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
	};
	void Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out, bool bStatic) const;
	void Put(const TArray<FShape>& Shapes, TArray<FString>& Out);

	TArray<FString> More;
	TUniquePtr<FPreviewScene> Scene;
};
