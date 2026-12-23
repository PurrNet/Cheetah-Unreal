#include "PurrCurveRows.h"

#include "Curves/CurveBase.h"
#include "Curves/CurveEvaluation.h"
#include "Curves/RichCurve.h"
#include "Hash/CityHash.h"
#include "PurrAssetRows.h"
#include "PurrCurves.h"
#include "PurrNames.h"
#include "UObject/UObjectIterator.h"

namespace
{
	FString Number(float Value)
	{
		return FMath::IsFinite(Value) ? FString::Printf(TEXT("%.9g"), Value) : FString(TEXT("0"));
	}

	// Where a weighted tangent ends, from its key: UE::Curves::WeightedEvalForTwoKeys's, with no sine of this machine's in it
	void Handle(float Tangent, float Weight, bool bWeighted, float Lasts, float& X, float& Y)
	{
		const float Steep = FMath::Sqrt(1 + Tangent * Tangent);
		const float Long = bWeighted ? Weight : FMath::Sqrt(Lasts * Lasts + Tangent * Lasts * (Tangent * Lasts)) * (1.0f / 3.0f);
		X = Long / Steep;
		Y = Tangent * X;
	}

	// What goes from a key to the next (curve_types in compiler/unreal/curves.inc)
	struct FBetween
	{
		const TCHAR* How = TEXT("Linear");
		float Leave = 0, Arrive = 0, LeaveAt = 0, ArriveAt = 0;

		FBetween(const FRichCurveKey& From, const FRichCurveKey& To)
		{
			const float Lasts = To.Time - From.Time;
			if (From.InterpMode == RCIM_Constant)
			{
				How = TEXT("Constant");
			}
			else if (From.InterpMode != RCIM_Linear && Lasts > 0)
			{
				const float OneThird = 1.0f / 3.0f;
				const bool bLeaves = From.TangentWeightMode == RCTWM_WeightedLeave || From.TangentWeightMode == RCTWM_WeightedBoth;
				const bool bArrives = To.TangentWeightMode == RCTWM_WeightedArrive || To.TangentWeightMode == RCTWM_WeightedBoth;
				if (!bLeaves && !bArrives)
				{
					How = TEXT("Cubic");
					Leave = From.Value + From.LeaveTangent * Lasts * OneThird;
					Arrive = To.Value - To.ArriveTangent * Lasts * OneThird;
					return;
				}
				How = TEXT("Weighted");
				float X, Y;
				Handle(From.LeaveTangent, From.LeaveTangentWeight, bLeaves, Lasts, X, Y);
				LeaveAt = X / Lasts;
				Leave = From.Value + Y;
				Handle(To.ArriveTangent, To.ArriveTangentWeight, bArrives, Lasts, X, Y);
				ArriveAt = 1 - X / Lasts;
				Arrive = To.Value - Y;
			}
		}
	};

	// ERichCurveExtrapolation as the match numbers it, which is Unreal's own. One that says None goes round, as Unreal's does
	int32 Past(ERichCurveExtrapolation How)
	{
		return How == RCCE_None ? int32(RCCE_Cycle) : int32(How);
	}
}

static_assert(RCCE_Cycle == 0 && RCCE_CycleWithOffset == 1 && RCCE_Oscillate == 2 && RCCE_Linear == 3 && RCCE_Constant == 4, "compiler/unreal/curves.inc has them by these numbers");

FPurrCurveRows::FPurrCurveRows(TConstArrayView<FString> Fields)
{
	TSet<FString> All;
	for (const FString& Line : Fields)
	{
		TArray<FString> Words;
		Line.ParseIntoArray(Words, TEXT("\t"));
		if (Words.Num() == 5 && Words[0] == TEXT("curves")) // curves <class> <its number, 0 for none> All|- Named|-
		{
			Numbers.Add(Words[1], FCString::Atoi(*Words[2]));
			bNamed = Words[4] == TEXT("Named");
			if (Words[3] == TEXT("All"))
			{
				All.Add(Words[1]);
			}
		}
		else if (Words.Num() == 3 && (Words[0].StartsWith(TEXT("FPurrCurve")) || Words[0] == TEXT("UCurveBase")))
		{
			Read.Add(Words[0] + TEXT(".") + Words[1]);
		}
	}
	for (TObjectIterator<UClass> It; It && All.Num(); ++It)
	{
		if (It->IsChildOf(UCurveBase::StaticClass()) && All.Contains(Purr::CodeName(**It)))
		{
			for (const UObject* One : FPurrAssetRows::Of(*It)) // Any can be sent, or chosen in a graph
			{
				NameOf(FPurrCurve(CastChecked<UCurveBase>(One)));
			}
		}
	}
}

int32 FPurrCurveRows::NumberOf(const UClass* Class) const
{
	const int32* Its = nullptr;
	for (; Class && !Its; Class = Class->GetSuperClass())
	{
		Its = Numbers.Find(Purr::CodeName(*Class));
	}
	return Its ? *Its : 0;
}

FString FPurrCurveRows::RowOf(const FPurrCurve& Curve)
{
	if (Curve.bAsset)
	{
		return FPurrAssetRows::RowOf(*Curve.Object);
	}
	const FString Drawn = Curve.Drawn();
	const FTCHARToUTF8 Letters(*Drawn);
	return FString::Printf(TEXT("Drawn_%016llx"), CityHash64(Letters.Get(), uint32(Letters.Length())));
}

FString FPurrCurveRows::NameOf(const FPurrCurve& Curve)
{
	if (Curve.IsNone())
	{
		return FString();
	}
	const FString Name = RowOf(Curve);
	if (!Rows.Contains(Name))
	{
		FRow& Row = Rows.Add(Name);
		TArray<FString> Has;
		if (bNamed && Curve.Object)
		{
			Has.Add(TEXT("purrName = \"") + Curve.Object->GetName().ReplaceCharWithEscapedChar() + TEXT("\""));
		}
		if (const int32 Number = Curve.Object ? NumberOf(Curve.Object->GetClass()) : 0)
		{
			Has.Add(FString::Printf(TEXT("purrClass = %d"), Number));
		}
		const FString Its = Keys(Curve);
		if (!Its.IsEmpty())
		{
			Has.Add(Its);
		}
		Row.Has = FString::Join(Has, TEXT(", "));
		Row.Line = Curve.bAsset ? Curve.Object->GetPathName() : TEXT("=") + Curve.Drawn();
	}
	return TEXT("UCurveBase.") + Name;
}

// `PurrKeys = [...], PurrCurves = [...]`: what simulated code reads of them, the keys of a vector's three one after another
FString FPurrCurveRows::Keys(const FPurrCurve& Whole) const
{
	TArray<FString> Points, Each;
	const auto Put = [this](FString& To, const TCHAR* Type, const TCHAR* Field, bool bSaid, const FString& Value)
	{
		if (bSaid && Reads(Type, Field))
		{
			To += FString::Printf(TEXT("%s%s = %s"), To.IsEmpty() ? TEXT("") : TEXT(", "), Field, *Value);
		}
	};
	for (const FRichCurve* Curve : Whole.Curves)
	{
		const TArray<FRichCurveKey>& Its = Curve->GetConstRefOfKeys();
		const TCHAR* const Kind = TEXT("FPurrCurve");
		const bool bDefault = Curve->DefaultValue != MAX_flt;
		FString One;
		Put(One, Kind, TEXT("First"), Points.Num() > 0, FString::FromInt(Points.Num()));
		Put(One, Kind, TEXT("Num"), Its.Num() > 0, FString::FromInt(Its.Num()));
		Put(One, Kind, TEXT("Before"), Past(Curve->PreInfinityExtrap) != RCCE_Constant, FString::FromInt(Past(Curve->PreInfinityExtrap)));
		Put(One, Kind, TEXT("After"), Past(Curve->PostInfinityExtrap) != RCCE_Constant, FString::FromInt(Past(Curve->PostInfinityExtrap)));
		Put(One, Kind, TEXT("Default"), bDefault, Number(Curve->DefaultValue));
		Put(One, Kind, TEXT("bDefault"), bDefault, TEXT("true"));
		Each.Add(One.IsEmpty() ? FString(TEXT("FPurrCurve { }")) : TEXT("FPurrCurve { ") + One + TEXT(" }"));
		for (int32 i = 0; i < Its.Num(); i++)
		{
			const TCHAR* const Of = TEXT("FPurrCurveKey");
			const FBetween To(Its[i], Its[FMath::Min(i + 1, Its.Num() - 1)]);
			FString Point;
			Put(Point, Of, TEXT("Time"), true, Number(Its[i].Time));
			Put(Point, Of, TEXT("Value"), true, Number(Its[i].Value));
			Put(Point, Of, TEXT("Leave"), To.Leave != 0, Number(To.Leave));
			Put(Point, Of, TEXT("Arrive"), To.Arrive != 0, Number(To.Arrive));
			Put(Point, Of, TEXT("LeaveAt"), To.LeaveAt != 0, Number(To.LeaveAt));
			Put(Point, Of, TEXT("ArriveAt"), To.ArriveAt != 0, Number(To.ArriveAt));
			Put(Point, Of, TEXT("How"), FCString::Strcmp(To.How, TEXT("Linear")) != 0, FString(TEXT("EPurrCurveHow.")) + To.How);
			Points.Add(TEXT("FPurrCurveKey { ") + Point + TEXT(" }"));
		}
	}
	FString Out;
	Put(Out, TEXT("UCurveBase"), TEXT("PurrKeys"), true, TEXT("[") + FString::Join(Points, TEXT(", ")) + TEXT("]"));
	Put(Out, TEXT("UCurveBase"), TEXT("PurrCurves"), true, TEXT("[") + FString::Join(Each, TEXT(", ")) + TEXT("]"));
	Put(Out, TEXT("UCurveBase"), TEXT("PurrAdjusts"), Whole.Adjusts.Num() > 0, TEXT("[") + FString::JoinBy(Whole.Adjusts, TEXT(", "), Number) + TEXT("]"));
	return Out;
}

FString FPurrCurveRows::Text() const
{
	FString Out;
	for (const TPair<FString, FRow>& Row : Rows)
	{
		Out += FString::Printf(TEXT("data UCurveBase %s { %s }\n"), *Row.Key, *Row.Value.Has);
	}
	return Out;
}

TArray<FString> FPurrCurveRows::Lines() const
{
	TArray<FString> Out;
	for (const TPair<FString, FRow>& Row : Rows)
	{
		Out.Add(TEXT("row\tUCurveBase\t") + Row.Value.Line);
	}
	return Out;
}
