#pragma once

#include "CoreMinimal.h"

class AActor;

/**
 * Unreal's Simulate Physics made the match's: each of these Actors that has it gets a Purr Body with its values, and what
 * a Physics Constraint ties to one comes too (notes/unreal/make-simulated.md). A right-click on an Actor calls this.
 */
namespace PurrMakeSimulated
{
	/** Whether one of them, or what's attached to it, has Unreal's physics to make the match's. */
	PURREDITOR_API bool Can(const TArray<AActor*>& Actors);

	/** Makes them, in one step to undo. Returns how many Actors of the level it changed. */
	PURREDITOR_API int32 Make(const TArray<AActor*>& Actors);

	/** The entry in the menu of a right-click on an Actor, in the viewport and the Outliner. */
	void Menu();
}
