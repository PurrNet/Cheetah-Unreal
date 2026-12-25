#pragma once

#include "CoreMinimal.h"

/** An error or a warning of the project's code: one of purr's, as it says them to a program (notes/messages.md), or the editor's own. */
struct FPurrSaid
{
	FPurrSaid() = default;
	explicit FPurrSaid(FString Why, bool bIsError = true) : bError(bIsError), Text(MoveTemp(Why)) {}
	/** One of a line, given as `purr unreal` writes a place: E:/Game/Source/Hero.cpp:12. */
	static FPurrSaid Of(const FString& Place, const TCHAR* Code, FString Why, bool bIsError = true);

	bool bError = true;
	FString Code;               // PUE0005. Empty for one with none, as File is
	FString File;               // Whole, with /
	int32 Line = 0, Column = 0; // From 1, 0 for none
	FString Text;
	FString Source;             // The line itself
	TArray<FString> Notes;
	FString Shown;              // As a terminal has it. Empty for the editor's own

	/** What's wrong and what mends it, for where a link says the place. */
	FString ToString() const;
	/** Says it in the Output Log, and in the Message Log with a link to its line. */
	void Log() const;
};

/** A file that purr read, or a folder and the ends of the names of those it reads there: what to build again after. */
struct FPurrRead
{
	FString Path;
	TArray<FString> Ends; // None for a file

	bool operator==(const FPurrRead& Other) const { return Path == Other.Path && Ends == Other.Ends; }
};

/** What one run of purr said, asked for its events (--messages json). */
struct FPurrHeard
{
	FPurrHeard() = default;
	explicit FPurrHeard(const TArray<uint8>& Bytes);

	TArray<FPurrSaid> Messages; // Its errors and warnings. What is only good to know isn't here
	TArray<FPurrRead> Reads;
	FString Text;               // Those as a terminal has them, with what a tool of its own said past it
};
