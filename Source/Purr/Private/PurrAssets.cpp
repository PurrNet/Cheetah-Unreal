#include "PurrAssets.h"

#include "Curves/CurveBase.h"
#include "NavAreas/NavArea_Null.h"
#include "PurrCurves.h"
#include "PurrNames.h"
#include "UObject/Class.h"

TArray<FPurrAssets::FRows> FPurrAssets::All;
TMap<const UClass*, int32> FPurrAssets::Types;
TMap<FSoftObjectPath, int32> FPurrAssets::Numbers;
TMap<FString, int32> FPurrAssets::Drawings;
TMap<FSoftObjectPath, int32> FPurrAssets::Areas;

void FPurrAssets::Learn(TConstArrayView<FString> Lines)
{
	All.Reset();
	Types.Reset();
	Numbers.Reset();
	Drawings.Reset();
	Areas.Reset();
	for (const FString& Line : Lines) // row <class> <path>, or =<a curve drawn>, in the match's order
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("navnumber\t")) && Line.ParseIntoArray(Words, TEXT("\t")) == 3)
		{
			Areas.Add(FSoftObjectPath(Words[2]), FCString::Atoi(*Words[1]));
			continue;
		}
		if (!Line.StartsWith(TEXT("row\t")) || Line.ParseIntoArray(Words, TEXT("\t")) != 3)
		{
			continue;
		}
		FRows* Its = All.FindByPredicate([&Words](const FRows& One) { return One.Of == Words[1]; });
		if (!Its)
		{
			Its = &All.AddDefaulted_GetRef();
			Its->Of = Words[1];
		}
		FRow& Row = Its->Rows.AddDefaulted_GetRef();
		if (Words[2].RemoveFromStart(TEXT("=")))
		{
			Row.Drawn = Words[2];
			Drawings.Add(Row.Drawn, Its->Rows.Num());
		}
		else
		{
			Row.Path = FSoftObjectPath(Words[2]);
			Numbers.Add(Row.Path, Its->Rows.Num());
		}
	}
}

void FPurrAssets::Again()
{
	for (FRows& Its : All)
	{
		for (FRow& Row : Its.Rows)
		{
			Row.Is.Reset();
			Row.bAsked = false;
		}
	}
	Types.Reset();
}

UObject* FPurrAssets::Find(const UClass* Type, int32 Number)
{
	if (Number <= 0)
	{
		return nullptr;
	}
	const int32* Known = Types.Find(Type);
	if (!Known)
	{
		int32 Of = INDEX_NONE;
		for (const UClass* Class = Type; Class && Of == INDEX_NONE; Class = Class->GetSuperClass())
		{
			const FString Name = Purr::CodeName(*Class);
			Of = All.IndexOfByPredicate([&Name](const FRows& One) { return One.Of == Name; });
		}
		Known = &Types.Add(Type, Of);
	}
	if (!All.IsValidIndex(*Known) || !All[*Known].Rows.IsValidIndex(Number - 1))
	{
		return nullptr;
	}
	UObject* Its = Is(All[*Known].Rows[Number - 1]);
	return Its && Its->IsA(Type) ? Its : nullptr;
}

// Loaded, or made of a curve drawn, as it's first asked for
UObject* FPurrAssets::Is(FRow& Row)
{
	if (!Row.bAsked)
	{
		Row.bAsked = true;
		if (Row.Drawn.IsEmpty())
		{
			Row.Is.Reset(Row.Path.TryLoad());
		}
		else
		{
			const FPurrCurve::FDrawing Drawing = FPurrCurve::Read(Row.Drawn);
			const UClass* Class = Drawing.Class.IsEmpty() ? nullptr : FindObject<UClass>(nullptr, *Drawing.Class);
			Row.Curves = Drawing.Curves;
			Row.Is.Reset(Class ? FPurrCurve::Make(*Class, Drawing) : nullptr);
			if (const int32* Its = Row.Is ? Drawings.Find(Row.Drawn) : nullptr)
			{
				Numbers.Add(FSoftObjectPath(Row.Is.Get()), int32(*Its)); // What the match gave can be sent back
			}
		}
	}
	return Row.Is.Get();
}

bool FPurrAssets::Number(const UObject* Asset, int32& Out)
{
	const int32* Its = Asset ? Numbers.Find(FSoftObjectPath(Asset)) : nullptr;
	if (const UCurveBase* Curve = Its ? nullptr : Cast<UCurveBase>(Asset))
	{
		Its = Drawings.Find(FPurrCurve(Curve).Drawn());
	}
	Out = Its ? *Its : 0;
	return !Asset || Its;
}

bool FPurrAssets::Area(const UClass* Class, int32& Out)
{
	const bool bNull = Class == UNavArea_Null::StaticClass(); // Which nobody walks, and has no number of its own
	const int32* Its = Class && !bNull ? Areas.Find(FSoftObjectPath(Class)) : nullptr;
	Out = bNull ? -1 : Its ? *Its : 0;
	return !Class || bNull || Its;
}

bool FPurrAssets::Number(const UScriptStruct& Struct, const void* Value, int32& Out)
{
	const FPurrCurve Curve(Struct, Value);
	if (Curve.Object)
	{
		return Number(Curve.Object, Out);
	}
	const int32* Its = Curve.IsNone() ? nullptr : Drawings.Find(Curve.Drawn());
	Out = Its ? *Its : 0;
	return Its || Curve.IsNone();
}

void FPurrAssets::Draw(const UScriptStruct& Struct, void* Value, int32 Number)
{
	FRows* Curves = All.FindByPredicate([](const FRows& One) { return One.Of == TEXT("UCurveBase"); });
	FRow* Row = Curves && Curves->Rows.IsValidIndex(Number - 1) ? &Curves->Rows[Number - 1] : nullptr;
	const UCurveBase* Asset = Row ? Cast<UCurveBase>(Is(*Row)) : nullptr;
	FPurrCurve::Put(Struct, Value, Asset, Row ? Row->Curves : TArray<FRichCurve>());
}
