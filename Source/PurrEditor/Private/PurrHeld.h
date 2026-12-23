#pragma once

#include "CoreMinimal.h"
#include "PurrPlaces.h"

/** A method of the project's that the last build's schedule keeps on one thread, with the line to change for it (notes/unreal/thread-hints.md). */
struct FPurrHeld
{
	FPurrPlace Place;
	FString Says;

	/** By purr's name of the method, of a schedule's lines. Only what an event in the line's stead would free. */
	static TMap<FString, FPurrHeld> Of(const TArray<FString>& Schedule, const FPurrPlaces& Places);
	/** Puts the last build's in the Message Log. */
	static void Say();
	/** The method a line of a schedule begins with: "stage 4  AHero_Move  (per entity)". Empty for the lines under it. */
	static FString Method(const FString& Line);
};
