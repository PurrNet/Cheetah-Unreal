#pragma once

#include "CoreMinimal.h"
#include "Curves/RichCurve.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"

/**
 * The project's data assets and curves in the match, which has each as a row of a type and names one by its place among
 * them, 0 for none. Of the match that runs, as a process has one.
 */
class FPurrAssets
{
public:
	/** The build's, from its game.fields. None: forgets them. */
	static void Learn(TConstArrayView<FString> Lines);
	/** A Blueprint was compiled, so assets of it are others: each is found again. */
	static void Again();
	/** The asset a value of a field of this class names. What isn't in memory yet is loaded, and then stays. */
	static UObject* Find(const UClass* Type, int32 Number);
	/** Whether the match has the asset, or it's none, and by which number. */
	static bool Number(const UObject* Asset, int32& Out);
	/** ...and a struct that is a curve (FPurrCurve::IsOne), by its External Curve or by its keys. */
	static bool Number(const UScriptStruct& Struct, const void* Value, int32& Out);
	/** ...and a NavMesh area's class, which the match has a number of where some ground or link of it is. */
	static bool Area(const UClass* Class, int32& Out);
	/** Sets such a struct to the curve of that number. */
	static void Draw(const UScriptStruct& Struct, void* Value, int32 Number);

private:
	struct FRow
	{
		FSoftObjectPath Path;
		TStrongObjectPtr<UObject> Is;
		FString Drawn; // A curve that is no asset (FPurrCurve::Drawn)
		TArray<FRichCurve> Curves;
		bool bAsked = false;
	};
	struct FRows
	{
		FString Of; // The class they all derive from
		TArray<FRow> Rows;
	};
	static UObject* Is(FRow& Row);
	static TArray<FRows> All;
	static TMap<const UClass*, int32> Types; // Which of those a field's class is of, INDEX_NONE for none
	static TMap<FSoftObjectPath, int32> Numbers;
	static TMap<FString, int32> Drawings; // ...of what has no path
	static TMap<FSoftObjectPath, int32> Areas;
};
