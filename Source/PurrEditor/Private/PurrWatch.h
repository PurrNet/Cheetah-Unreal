#pragma once

#include "CoreMinimal.h"
#include "PurrSaid.h"

/** Hears of a change to what purr read of the project, which it says of each run (FPurrHeard::Reads). */
class FPurrWatch
{
public:
	~FPurrWatch() { End(); }
	/** Follows these in place of those before. */
	void Follow(const TArray<FPurrRead>& Reads);
	void End();
	/** Called as one of them is written, added or removed. */
	TFunction<void()> OnChanged;

private:
	struct FFolder
	{
		FString Path;
		FDelegateHandle Handle;
	};
	TArray<FPurrRead> Read;
	TArray<FFolder> Folders;
};
