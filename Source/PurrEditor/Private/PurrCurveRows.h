#pragma once

#include "CoreMinimal.h"

class UCurveBase;
struct FPurrCurve;
struct FRichCurve;

/**
 * The curves in the match: each a row of `UCurveBase`, the project's assets and those drawn in Details alike
 * (compiler/unreal/curves.inc, notes/unreal/curves.md). One is written once, whatever has it, with what Unreal works out
 * between two keys worked out as far as no time asked for changes.
 */
class FPurrCurveRows
{
public:
	/** Fields: game.fields, whose `curves` lines are the classes of them, and those simulated code names. */
	explicit FPurrCurveRows(TConstArrayView<FString> Fields);

	/** `UCurveBase.Recoil_1a2b3c4d`: one's name in the match, which has it from now on. Empty for none. */
	FString NameOf(const FPurrCurve& Curve);
	/** ...without the type, before there are rows: `Recoil_1a2b3c4d`, or `Drawn_` and a hash of its keys for one that is no asset. */
	static FString RowOf(const FPurrCurve& Curve);
	/** `data UCurveBase Recoil_1a2b3c4d { ... }`, a line for each, once all are named. */
	FString Text() const;
	/** `row UCurveBase <path>` for each in the same order, or `=` and what was drawn (FPurrAssets::Learn). */
	TArray<FString> Lines() const;

private:
	FString Keys(const FPurrCurve& Whole) const;
	bool Reads(const TCHAR* Type, const TCHAR* Field) const { return Read.Contains(FString::Printf(TEXT("%s.%s"), Type, Field)); }
	int32 NumberOf(const UClass* Class) const;

	struct FRow
	{
		FString Has, Line;
	};
	TSortedMap<FString, FRow> Rows; // By name, so that the same curves are the same text
	TMap<FString, int32> Numbers;
	TSet<FString> Read;
	bool bNamed = false;
};
