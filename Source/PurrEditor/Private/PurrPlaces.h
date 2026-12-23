#pragma once

#include "CoreMinimal.h"

/** Where a part of the match was written: a line of the project's C++ or of a .purr file, or a node of a Blueprint. */
struct FPurrPlace
{
	FString Name; // As its author has it: AHero::Move
	FString File; // Empty for what purr or a package made
	int32 Line = 0, Column = 0;
	FString Blueprint; // Its asset, where the file is what was written of one

	bool IsKnown() const { return !File.IsEmpty(); }
	/** Hero.cpp:88, or BP_Hero. */
	FString ToString() const;
	/** Opens the code editor at the line, or the Blueprint at the node. */
	void Open() const;
};

/** A piece of a line of purr's: words, or a name or a place that opens. */
struct FPurrSpan
{
	FString Text;
	FPurrPlace Place;
	FString Tip; // Empty: where the place is
};

/** The names and lines of the match's Purr as the project's own, by what the last build left beside it (notes/unreal/schedule-window.md). */
class FPurrPlaces
{
public:
	/** Reads them again where there was another build since. Whether there was. */
	bool Renew();

	/** What purr has under this name. Null for none of the project's. */
	const FPurrPlace* Find(const FString& Purr) const { return Names.Find(Purr); }

	/** Where a line of the match's Purr was written. Not known for one the build made. */
	FPurrPlace At(int32 Line) const;

	/** Purr's own text, a line of it, with the project's names and places in it. */
	TArray<FPurrSpan> Read(const FString& Line) const;

	/** The last build's file of this name. */
	static FString Built(const TCHAR* File);

private:
	struct FMapped
	{
		int32 Line;
		FPurrPlace Place;
	};
	FPurrPlace Mapped(const FString& File, int32 Line, int32 Column, TMap<FString, FString>& Blueprints) const;

	TMap<FString, FPurrPlace> Names;
	TSet<FString> Lowered; // The names whose lines are game.purr's, known or not
	TArray<FMapped> Lines; // Of game.purr, in its order
	FDateTime Of = FDateTime::MinValue();
};
