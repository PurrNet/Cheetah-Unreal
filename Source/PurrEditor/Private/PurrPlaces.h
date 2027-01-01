#pragma once

#include "CoreMinimal.h"

/** Where a part of the match was written: a line of the project's C++ or of a .purr file, or a node of a Blueprint. */
struct FPurrPlace
{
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

/** A line of the project's to change, and what for. */
struct FPurrThreadHint
{
	FPurrPlace Place;
	FString Says;
};

/** The schedule purr left beside the last build, in the project's own names and places. */
class FPurrPlaces
{
public:
	/**
	 * Reads it again where there was another build since. Whether there was. `bHintsAlone` reads its Hints and nothing
	 * else: each build of a match that's playing asks for them, and all the lines hold the editor up a moment.
	 */
	bool Renew(bool bHintsAlone = false);

	/** Where the system or the view of this name is written. Null for none of the project's. */
	const FPurrPlace* Find(const FString& Name) const { return Names.Find(Name); }

	/** The place of a line of a file purr names. Not known for one the build or the plugin made. */
	static FPurrPlace At(const FString& File, int32 Line, int32 Column);
	/** Logs an error the game's code met there: by its node, in the Blueprint too, or by its file and line. */
	static void Say(const FString& Text, const FString& File, int32 Line);

	/** Each line of the text. */
	TArray<TArray<FPurrSpan>> Lines;
	/** What keeps a method on one thread, where an event in its stead would free it. */
	TArray<FPurrThreadHint> Hints;
	/** When it was built. */
	FDateTime Of = FDateTime::MinValue();

private:
	TMap<FString, FPurrPlace> Names;
};
