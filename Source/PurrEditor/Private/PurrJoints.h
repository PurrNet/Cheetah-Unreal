#pragma once

#include "CoreMinimal.h"
#include "PurrBodies.h"

class UPhysicsConstraintComponent;

/** A level's Physics Constraints as the match's joints: what each leaves free is which of Box3D's it is. */
namespace PurrJoints
{
	/**
	 * A Spawn a line for each that holds a simulated Actor, whose names in the level's text are `Names`. Those it names
	 * are added to `Named`. One the match has no joint for is warned of, and is nothing. What one has set that does nothing
	 * in the match is added to `Ignored`.
	 */
	FString Write(UWorld* Level, const TMap<const AActor*, FString>& Names, TSet<const AActor*>& Named, bool bCoded, const TSet<const AActor*>& Own, TArray<FPurrIgnored::FOne>& Ignored);

	/**
	 * Where simulated code holds constraints (bCoded, compiler/unreal/constraints.inc), each of a simulated Actor's own as a
	 * child of it, with its settings as Unreal has them: the match makes its joint, and makes it again as code changes it. What
	 * it holds is here only where that's its own Actor or the world, which its class can say: Write asks for the rest.
	 */
	void Hold(const AActor* Actor, bool bSample, TArray<FPurrBodies::FChild>& Out, TArray<FPurrIgnored::FOne>& Ignored);
	/** Whether the match has a joint of it, and what of it it leaves out, with what to do. Nothing of one of Unreal's own. */
	bool Takes(const UPhysicsConstraintComponent* Joint, TArray<FString>& Notes);
	/** Whether one of an Actor's own holds something as it's spawned. */
	bool Holds(const AActor& Actor);

	/** What Write asks for one of those with, and what hears it, which a level's text has once. */
	extern const TCHAR* const Asks;
	extern const TCHAR* const Heard;
}
