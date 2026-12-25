#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrWatch.h"

class FPurrProgram;

/**
 * Keeps the C++ headers of what the project shares from Purr, its .purr files and the packages of its purr.packages, as
 * they're saved (notes/unreal/shared-libraries.md). Unreal's own build does the same with no editor open, by the script
 * this leaves it, which names the purr this machine has.
 */
class FPurrShared
{
public:
	FPurrShared();
	~FPurrShared();
	void Begin();
	void End();
	/** Waits for the headers being written: a build is about to read them. */
	void Finish();

	/** Whether the project has a purr.packages, which its match is then built with. */
	static bool HasPackages();

private:
	bool Follow(float);
	void Done();
	static void WriteScript(const FString& Purr);

	FTSTicker::FDelegateHandle Ticker;
	FPurrWatch Watch;
	double Changed = 0; // When something last was, until its headers are written. Files come a few at a time
	TUniquePtr<FPurrProgram> Program;
};
