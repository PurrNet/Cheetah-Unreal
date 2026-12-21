#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "purr_unreal.h"

/** The player's input that the game's own code sets (Session::SetInput), held for the match: notes/unreal/input.md. */
class FPurrGiven
{
public:
	/** False, and it was said why, for what no match takes. */
	bool Set(const UScriptStruct& Struct, const void* Value);
	/** The last one set to the match, where it hasn't it. False, and it was said why, where the match refuses it. */
	bool Give(const purr_unreal_api& Api, purr_unreal_match* Match);
	/** Before each frame: one the match wasn't ready for, or that a build which came in since hasn't. */
	void Renew(const purr_unreal_api& Api, purr_unreal_match* Match);
	/** Another match is to have it. */
	void Again();

private:
	struct FHeld
	{
		TArray<ANSICHAR> Name;
		Purr::FArgument Value;
	};
	bool Refuse(const FString& Why);

	const UScriptStruct* Of = nullptr; // The struct the names below are of: compared, never read
	FString Name;                      // As C++ has it, FAim. Empty for none set yet
	TArray<FHeld> Fields;
	uint64 Build = 0;                  // The match's when it was given
	bool bWaits = false;
	FString Said;                      // The last problem, said once while it lasts
};
