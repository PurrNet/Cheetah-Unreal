#include "PurrAssetRows.h"

#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Curves/CurveBase.h"
#include "Engine/DataAsset.h"
#include "Engine/DataTable.h"
#include "Hash/CityHash.h"
#include "PurrNames.h"
#include "Simulated.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

FPurrAssetRows::FPurrAssetRows(TConstArrayView<FString> Fields)
{
	const bool bNames = Fields.Contains(TEXT("tables\tnames")); // The code asks which rows a table has, of any
	for (const FString& Line : Fields) // asset <class> <family> <its number, 0 for none> Named|-
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("rows\t")) && Line.ParseIntoArray(Words, TEXT("\t")) == 5) // rows <USTRUCT> <its type> <its family's> <its number>
		{
			RowTypes.Add(Words[1], { Words[2], Words[3], TEXT("PurrRows_") + Words[3].LeftChop(8), FCString::Atoi(*Words[4]) }); // Without _PurrRow
			continue;
		}
		if (!Line.StartsWith(TEXT("asset\t")) || Line.ParseIntoArray(Words, TEXT("\t")) != 5)
		{
			continue;
		}
		Numbers.Add(Words[1], FCString::Atoi(*Words[3]));
		if (!Kinds.ContainsByPredicate([&Words](const FKind& One) { return One.Name == Words[2]; }))
		{
			Kinds.Add({ Words[2], Words[4] == TEXT("Named"), {} });
		}
	}
	if (Kinds.IsEmpty())
	{
		return;
	}
	TMap<FString, const UClass*> Found;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (Purr::IsAsset(*It) && !It->HasAnyClassFlags(CLASS_NewerVersionExists) && FamilyOf(*It) == *It)
		{
			Found.Add(Purr::CodeName(**It), *It);
		}
	}
	for (FKind& Kind : Kinds)
	{
		const UClass* const* Class = Found.Find(Kind.Name);
		if (Class && *Class == UDataTable::StaticClass())
		{
			for (const FTable& One : Tables())
			{
				Kind.Rows.Add({ One.Path, bNames || RowTypeOf(One.Row) ? One.Load() : nullptr });
			}
		}
		else if (Class)
		{
			for (const UObject* One : Of(*Class))
			{
				Kind.Rows.Add({ One->GetPathName(), One });
			}
		}
		else
		{
			Missing.Add(Kind.Name);
		}
	}
}

int32 FPurrAssetRows::NumberOf(const UObject& Asset) const
{
	for (const UClass* Class = Asset.GetClass(); Class; Class = Class->GetSuperClass())
	{
		if (const int32* Number = Numbers.Find(Purr::CodeName(*Class)))
		{
			return *Number;
		}
	}
	return 0;
}

const FPurrAssetRows::FRowType* FPurrAssetRows::RowTypeNamed(const UScriptStruct& Struct) const
{
	return RowTypes.Find(Purr::CodeName(Struct));
}

const FPurrAssetRows::FRowType* FPurrAssetRows::RowTypeOf(const UScriptStruct* Struct) const
{
	for (; Struct; Struct = Cast<UScriptStruct>(Struct->GetSuperStruct()))
	{
		if (const FRowType* Its = RowTypeNamed(*Struct))
		{
			return Its;
		}
	}
	return nullptr;
}

const UClass* FPurrAssetRows::FamilyOf(const UClass* Class)
{
	while (Class != UCurveBase::StaticClass() && Class != UDataTable::StaticClass() && Class->GetSuperClass() != UDataAsset::StaticClass() && Class->GetSuperClass() != UPrimaryDataAsset::StaticClass() && Class->GetSuperClass())
	{
		Class = Class->GetSuperClass();
	}
	return Class;
}

// In an order that is the same on every machine
static TArray<FAssetData> AssetsOf(const UClass* Class)
{
	IAssetRegistry& Registry = IAssetRegistry::GetChecked();
	if (!Registry.IsSearchAllAssets())
	{
		Registry.SearchAllAssets(true); // A commandlet's, which looks for none by itself
	}
	else if (Registry.IsLoadingAssets())
	{
		Registry.WaitForCompletion();
	}
	FARFilter Filter;
	Filter.ClassPaths.Add(Class->GetClassPathName());
	Filter.bRecursiveClasses = true;
	TArray<FAssetData> Found;
	Registry.GetAssets(Filter, Found);
	Found.Sort([](const FAssetData& A, const FAssetData& B) { return A.GetObjectPathString() < B.GetObjectPathString(); });
	return Found;
}

TArray<UObject*> FPurrAssetRows::Of(const UClass* Class)
{
	TArray<UObject*> All;
	for (const FAssetData& One : AssetsOf(Class))
	{
		UObject* Is = One.GetAsset();
		if (Is && Is->IsA(Class) && !RowOf(*Is).IsEmpty())
		{
			All.AddUnique(Is);
		}
	}
	return All;
}

TArray<FPurrAssetRows::FTable> FPurrAssetRows::Tables()
{
	TArray<FTable> All;
	for (const FAssetData& One : AssetsOf(UDataTable::StaticClass()))
	{
		const UDataTable* Its = One.IsAssetLoaded() ? Cast<UDataTable>(One.GetAsset()) : nullptr;
		const UScriptStruct* Row = Its ? Its->GetRowStruct() : LoadObject<UScriptStruct>(nullptr, *One.GetTagValueRef<FString>(TEXT("RowStructure")), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (One.PackageName != GetTransientPackage()->GetFName())
		{
			All.Add({ One.GetObjectPathString(), Row });
		}
	}
	return All;
}

const UDataTable* FPurrAssetRows::FTable::Load() const
{
	return LoadObject<UDataTable>(nullptr, *Path);
}

FString FPurrAssetRows::RowOf(const UObject& Asset)
{
	return Asset.IsAsset() && Asset.GetOutermost() != GetTransientPackage() ? RowOf(Asset.GetPathName()) : FString();
}

FString FPurrAssetRows::RowOf(const FString& Path)
{
	const FTCHARToUTF8 Bytes(*Path);
	return FString::Printf(TEXT("%s_%08x"), *Purr::CodeName(FSoftObjectPath(Path).GetAssetName()), uint32(CityHash64(Bytes.Get(), uint32(Bytes.Length()))));
}

FString FPurrAssetRows::NameOf(const UObject& Asset)
{
	const FString Row = RowOf(Asset);
	return Row.IsEmpty() ? Row : Purr::CodeName(*FamilyOf(Asset.GetClass())) + TEXT(".") + Row;
}
