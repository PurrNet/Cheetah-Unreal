#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"
#include "PurrWatch.h"

class FPurrBuildRun;
class FPurrLevel;

/** While Play runs a match, builds it again as the project's C++ is saved, a Blueprint compiled, a data asset or a Data Table changed or an Input Action mapped otherwise, and the match goes on in it. */
class FPurrReload
{
public:
	FPurrReload();
	~FPurrReload();
	/** Level: whose match was just built, by its package's name. */
	void Begin(const FString& Level);
	void End();
	/** Called as purr begins on the files that a build of its is made from... */
	TFunction<void()> OnBuilding;
	/** ...as it's whole... */
	TFunction<void()> OnBuilt;
	/** ...or has errors. */
	TFunction<void()> OnFailed;
	/** Whether that build is what the project's code is now, once one that's under way is done. */
	bool IsCurrent(const FString& Level);

private:
	bool Step();
	void Done();
	bool Follow(float);

	FTSTicker::FDelegateHandle Ticker;
	FDelegateHandle Compiled, Edited;
	FPurrWatch Watch;
	struct FTables;
	TUniquePtr<FTables> Tables; // Hears of a Data Table's rows
	FString Built;
	bool bStale = false; // The last build failed
	double Changed = 0; // When something last was, until it's built. Files come a few at a time
	TUniquePtr<FPurrLevel> Reads; // The level it's of
	TUniquePtr<FPurrBuildRun> Run;
};
