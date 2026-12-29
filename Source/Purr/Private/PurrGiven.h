#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "purr_unreal.h"

class UPurrMatch;

namespace Purr
{
	/** The match of the game this machine's code runs for: In's, or else the one whose world ticks or the only one there is. Null for none. */
	UPurrMatch* RunningMatch(const UObject* In);
}

/** Arguments as purr_unreal.h has them, until it goes. */
struct FPurrParts
{
	purr_unreal_value Of(const Purr::FArgument& One)
	{
		static_assert(int32(Purr::FArgument::Struct) == PURR_UNREAL_STRUCT && int32(Purr::FArgument::List) == PURR_UNREAL_LIST, "the kinds are purr_unreal.h's");
		TArray<purr_unreal_value> Its;
		Its.Reserve(One.Parts.Num());
		for (const Purr::FArgument& Part : One.Parts)
		{
			Its.Add(Of(Part));
		}
		const purr_unreal_value* Parts = Its.IsEmpty() ? nullptr : Its.GetData(); // Which stays where it is as the array moves
		if (Parts) Held.Add(MoveTemp(Its));
		return { purr_unreal_kind(One.Kind), One.Bytes.GetData(), One.Size, One.Count, Parts };
	}

private:
	TArray<TArray<purr_unreal_value>> Held;
};

/** One of the player's inputs that the game's own code sets (Session::SetInput), held for the match: */
class FPurrGiven
{
public:
	/** False, and it was said why, for what no match takes. Called: the struct's name, as C++ has it. */
	bool Set(const UScriptStruct& Struct, const FString& Called, const void* Value);
	/** The last one set to the match, where it hasn't it. False, and it was said why, where the match refuses it. */
	bool Give(const purr_unreal_api& Api, purr_unreal_match* Match, bool bWaited);
	/** Before each frame: one the match wasn't ready for. The match keeps one it has over another build. */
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
	bool bWaits = false;
	FString Said;                      // The last problem, said once while it lasts
};
