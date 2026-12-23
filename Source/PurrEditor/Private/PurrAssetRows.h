#pragma once

#include "CoreMinimal.h"

class UDataTable;
class UScriptStruct;

/**
 * The project's data assets and Data Tables in the match: each a row, `UArmoryItem.Rifle_1a2b3c4d`, of the type the match has
 * for the class at the top of its family (compiler/unreal/assets.inc, notes/unreal/data-assets.md and data-tables.md).
 */
class FPurrAssetRows
{
public:
	/** Fields: game.fields, whose `asset` lines are the classes simulated code uses, and `rows` the USTRUCTs of the tables it reads. */
	explicit FPurrAssetRows(TConstArrayView<FString> Fields);

	struct FRow
	{
		FString Path;
		const UObject* Is = nullptr; // Nothing for a Data Table of rows the code doesn't ask for, which isn't loaded
	};
	struct FKind
	{
		FString Name; // The match's, which is the class's in C++
		bool bNamed = false;
		TArray<FRow> Rows;
	};
	TArray<FKind> Kinds;
	/** The class an asset is of among those the match tells apart, as it numbers them, 0 where it asks of none. */
	int32 NumberOf(const UObject& Asset) const;

	struct FRowType // A USTRUCT whose rows the code reads
	{
		FString Type;   // The match's `data` type for its own members
		FString Family; // ...the one a row is, of the USTRUCT at the top
		FString List;   // Which of UDataTable's fields has those rows
		int32 Number = 0;
	};
	/** Of a table's Row Structure: its own or the nearest above it. Null where the code reads none of those. */
	const FRowType* RowTypeOf(const UScriptStruct* Struct) const;
	const FRowType* RowTypeNamed(const UScriptStruct& Struct) const;
	/** The classes Unreal hasn't, though the project's C++ does. */
	TArray<FString> Missing;

	/** The class at the top of a data asset's family: the first below Unreal's own. UCurveBase, for a curve (PurrCurveRows.h). */
	static const UClass* FamilyOf(const UClass* Class);
	/** The project's assets of a class and of those that derive from it, in an order that is the same on every machine. */
	static TArray<UObject*> Of(const UClass* Class);
	struct FTable
	{
		FString Path;
		const UScriptStruct* Row = nullptr; // Its Row Structure
		const UDataTable* Load() const;
	};
	/** ...and its Data Tables, none of them loaded for it. */
	static TArray<FTable> Tables();
	/** `Rifle_1a2b3c4d`: by its path, so that a graph can name one before the rows are written. Empty for one that is no asset of its own. */
	static FString RowOf(const UObject& Asset);
	static FString RowOf(const FString& Path);
	/** ...and with its family: `UArmoryItem.Rifle_1a2b3c4d`. */
	static FString NameOf(const UObject& Asset);

private:
	TMap<FString, int32> Numbers;
	TMap<FString, FRowType> RowTypes;
};
