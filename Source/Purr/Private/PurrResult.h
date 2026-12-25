#pragma once

#include "CoreMinimal.h"
#include "UObject/StructOnScope.h"

class UPurrMatch;

/**
 * What Match::Result gives this machine's own code: a copy of the match's, made once a frame for whoever reads it. A change
 * made to it is none of the match's, so the next frame says so.
 */
class FPurrResult
{
public:
	/** Match: null for none, where it's as one starts. Frame: the match's, a copy for each. */
	void* Get(const UPurrMatch* Match, const UScriptStruct& Struct, uint64 Frame);
	void Check();

private:
	FStructOnScope Shown;
#if !UE_BUILD_SHIPPING
	FStructOnScope Was; // Shown, as it was copied
#endif
	uint64 At = 0;
	FString Said; // The last problem, said once while it lasts
};
