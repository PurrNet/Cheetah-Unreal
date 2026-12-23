#pragma once

#include "CoreMinimal.h"
#include "InputAction.h"
#include "UObject/StrongObjectPtr.h"

class FObjectProperty;

/**
 * How far the value of each Input Action that simulated code reads can go, by the keys the project maps to it: the constants
 * that the player's input is held to as it goes into the match, so a changed client can say no more than a stick or a key
 * does (notes/unreal/input.md).
 */
class PURREDITOR_API FPurrActionLimits
{
public:
	/** Fields: the lines of game.fields. */
	explicit FPurrActionLimits(const TArray<FString>& Fields);
	/** One of the match's Actors, or a class's defaults, whose properties say which actions are read. */
	void Take(const UObject* Of);
	/** The constants, as Purr. Empty where no action is read. */
	FString Text() const;

private:
	struct FRead
	{
		FString Class, Property, Field;
		TSet<TStrongObjectPtr<const UInputAction>> Assets; // Which it may be, and each counts
	};
	TArray<FRead> Reads;
	TMap<const UClass*, TArray<TPair<int32, const FObjectProperty*>>> Holds; // What a class has of them
};
