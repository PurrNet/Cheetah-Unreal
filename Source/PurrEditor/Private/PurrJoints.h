#pragma once

#include "CoreMinimal.h"

class UPhysicsConstraintComponent;

/** A level's Physics Constraints as the match's joints: what each leaves free is which of Box3D's it is. */
namespace PurrJoints
{
	/**
	 * A Spawn a line for each that holds a simulated Actor, whose names in the level's text are `Names`. Those it names
	 * are added to `Named`. One the match has no joint for is warned of, and is nothing.
	 */
	FString Write(UWorld* Level, const TMap<const AActor*, FString>& Names, TSet<const AActor*>& Named);
}
