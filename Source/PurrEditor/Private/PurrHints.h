#pragma once

#include "CoreMinimal.h"

class AActor;
class UActorComponent;

/** How the match treats a component. */
enum class EPurrHint : uint8
{
	Simulated, // The match has it: Why says what it is there
	Unreal,    // The match doesn't see it and doesn't need to
	NotTaken,  // One would expect it to matter, and it's left out: Why says what to do
};

/** What the match takes of an Actor of a level, in the bake's own words. */
struct FPurrHint
{
	struct FRow
	{
		TWeakObjectPtr<const UActorComponent> Part; // Null: of the Actor itself
		FString Name;
		EPurrHint Is;
		FString Why;
	};
	bool bSimulated = false; // It's an Actor of the match, and not scenery
	bool bLinks = false;     // ...or a Nav Link Proxy, or another with links
	TArray<FRow> Rows;

	bool Misses() const { return Rows.ContainsByPredicate([](const FRow& Row) { return Row.Is == EPurrHint::NotTaken; }); }
	/** Whether the match has anything to say of it at all. */
	bool IsShown() const { return bSimulated || Rows.ContainsByPredicate([](const FRow& Row) { return Row.Is != EPurrHint::Unreal; }); }
	/** What the Outliner's mark says. */
	FString Tip() const;
};

namespace PurrHints
{
	/** Worked out as it's first asked, and again after the Actor changes. */
	const FPurrHint& Of(const AActor* Actor);
	/** The Outliner's column and the Details of a simulated Actor. */
	void Begin();
	void End();
}
