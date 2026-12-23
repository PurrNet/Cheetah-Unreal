#pragma once

#include "CoreMinimal.h"
#include "Curves/RichCurve.h"

class UCurveBase;

/**
 * A curve as the match has it (notes/unreal/curves.md): an asset of the project's, or keys drawn in Details, of one FRichCurve,
 * of a vector's three or of a color's four. Points at what it was taken from.
 */
struct PURR_API FPurrCurve
{
	/** What Drawn wrote, read. */
	struct FDrawing
	{
		FString Class; // Empty for a struct's
		TArray<float> Adjusts;
		TArray<FRichCurve> Curves;
	};

	explicit FPurrCurve(const UCurveBase* Of);
	/** Struct: one IsOne says yes to. */
	FPurrCurve(const UScriptStruct& Struct, const void* Value);

	/** Whether a struct of Unreal's is a curve: FRichCurve, FRuntimeFloatCurve, FRuntimeVectorCurve or FRuntimeCurveLinearColor. */
	static bool IsOne(const UScriptStruct* Struct);

	/** Null for one drawn in a struct. */
	const UCurveBase* Object = nullptr;
	/** Whether that is an asset of the project's, which goes by its path, and no part of another object. */
	bool bAsset = false;
	TArray<const FRichCurve*, TInlineAllocator<4>> Curves;
	/** A UCurveLinearColor's Adjust Hue and the rest, in the order compiler/unreal/curves.inc has them. */
	TArray<float> Adjusts;

	/** No asset and no keys: the match's none. */
	bool IsNone() const;
	/** One drawn, to the last bit: `/Script/Engine.CurveFloat|Its_Name:0403...` of an object that is no asset, `:0403...` of a struct. */
	FString Drawn() const;
	static FDrawing Read(const FString& Drawn);
	/** Sets a struct IsOne says yes to, to an asset or to what was drawn. */
	static void Put(const UScriptStruct& Struct, void* Value, const UCurveBase* Asset, TConstArrayView<FRichCurve> Curves);
	/** One with these keys, for a pointer to a curve that is no asset of the project's. Null for a class with no such curves. */
	static UCurveBase* Make(const UClass& Class, const FDrawing& Drawn);

private:
	void Take(const UCurveBase& Of);
};
