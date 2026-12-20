#pragma once

#include "Containers/Ticker.h"
#include "CoreMinimal.h"

class FPurrBuildRun;

/** While Play runs a match, builds it again as the project's C++ is saved or a Blueprint compiled, and the match goes on in it. */
class FPurrReload
{
public:
	FPurrReload();
	~FPurrReload();
	void Begin();
	void End();

private:
	bool Follow(float);

	FTSTicker::FDelegateHandle Ticker;
	FDelegateHandle Saved, Compiled;
	FString Watched;
	double Changed = 0; // When something last was, until it's built. Files come a few at a time
	TUniquePtr<FPurrBuildRun> Run;
};
