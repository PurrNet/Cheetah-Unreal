#pragma once

#include "CoreMinimal.h"

class ULandscapeHeightfieldCollisionComponent;

/** What one of a Landscape's collision components has of its ground, out of Unreal's own collision. */
struct FPurrGroundPart
{
	FString Path; // The component's
	FString Of;   // The Landscape, its grid and what the match has of it beside its ground, which one field has one of
	FString Has;  // The last of those: friction, bounce and what meets it
	FTransform Place;
	FIntPoint Cell; // Which of its Landscape's components it is, along x and y
	int32 Quads = 0, Span = 0; // The collision's quads along a side, and how many of the Landscape's own they go over
	TArray<uint16> Heights; // (Quads + 1) squared
	TArray<uint8> Holes;    // Quads squared, 1 at a hole. None where it has none

	/** False where the component has no heights, which Said says. */
	PURREDITOR_API static bool Read(const ULandscapeHeightfieldCollisionComponent* Land, const FString& Has, FPurrGroundPart& Out, FString& Said);
};

/**
 * A Landscape as the match has it: a height field of the heights its own collision has, holes and all, for as many of its
 * collision's components as fit in one, so that nothing meets an edge between two of them.
 */
struct FPurrGround
{
	FTransform Place;   // Its body's: the field lies along the body's x and z, and Unreal's up is the body's y
	double Low = 0, High = 0;
	TArray<uint8> Data; // As packages/box3d/bridge.c reads one, version 2
	FString Has;

	/** The fields that Parts make, in their order. */
	PURREDITOR_API static TArray<FPurrGround> Of(TConstArrayView<const FPurrGroundPart*> Parts);
};
