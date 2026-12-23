#include "PurrCurves.h"

#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/Package.h"

namespace
{
	TArrayView<FRichCurve> CurvesOf(UCurveBase& Of)
	{
		if (UCurveFloat* Float = Cast<UCurveFloat>(&Of)) return MakeArrayView(&Float->FloatCurve, 1);
		if (UCurveVector* Vector = Cast<UCurveVector>(&Of)) return MakeArrayView(Vector->FloatCurves);
		if (UCurveLinearColor* Color = Cast<UCurveLinearColor>(&Of)) return MakeArrayView(Color->FloatCurves);
		return {};
	}

	TArray<float*, TInlineAllocator<7>> AdjustsOf(UCurveBase& Of)
	{
		UCurveLinearColor* Its = Cast<UCurveLinearColor>(&Of);
		if (!Its) return {};
		return { &Its->AdjustHue, &Its->AdjustSaturation, &Its->AdjustBrightness, &Its->AdjustBrightnessCurve, &Its->AdjustVibrance, &Its->AdjustMinAlpha, &Its->AdjustMaxAlpha };
	}

	// A curve's keys, read or written
	void Pass(FArchive& Of, FRichCurve& Curve)
	{
		int32 Count = Curve.Keys.Num();
		Of << Curve.PreInfinityExtrap << Curve.PostInfinityExtrap << Curve.DefaultValue << Count;
		if (Of.IsLoading())
		{
			TArray<FRichCurveKey> Keys;
			Keys.SetNum(Of.IsError() ? 0 : FMath::Clamp(Count, 0, int32(Of.TotalSize())));
			Curve.SetKeys(Keys);
		}
		for (FRichCurveKey& Key : Curve.Keys)
		{
			Of << Key.InterpMode << Key.TangentMode << Key.TangentWeightMode << Key.Time << Key.Value
				<< Key.ArriveTangent << Key.ArriveTangentWeight << Key.LeaveTangent << Key.LeaveTangentWeight;
		}
	}
}

FPurrCurve::FPurrCurve(const UCurveBase* Of)
{
	if (Of)
	{
		Take(*Of);
	}
}

FPurrCurve::FPurrCurve(const UScriptStruct& Struct, const void* Value)
{
	if (&Struct == FRuntimeFloatCurve::StaticStruct())
	{
		const FRuntimeFloatCurve& Its = *static_cast<const FRuntimeFloatCurve*>(Value);
		if (Its.ExternalCurve) Take(*Its.ExternalCurve);
		else Curves.Add(&Its.EditorCurveData);
	}
	else if (&Struct == FRuntimeVectorCurve::StaticStruct())
	{
		const FRuntimeVectorCurve& Its = *static_cast<const FRuntimeVectorCurve*>(Value);
		if (Its.ExternalCurve) Take(*Its.ExternalCurve);
		else for (const FRichCurve& One : Its.VectorCurves) Curves.Add(&One);
	}
	else if (&Struct == FRuntimeCurveLinearColor::StaticStruct())
	{
		const FRuntimeCurveLinearColor& Its = *static_cast<const FRuntimeCurveLinearColor*>(Value);
		if (Its.ExternalCurve) Take(*Its.ExternalCurve);
		else for (const FRichCurve& One : Its.ColorCurves) Curves.Add(&One);
	}
	else Curves.Add(static_cast<const FRichCurve*>(Value));
}

void FPurrCurve::Take(const UCurveBase& Of)
{
	Object = &Of;
	bAsset = Of.IsAsset() && Of.GetOutermost() != GetTransientPackage();
	for (const FRichCurve& One : CurvesOf(const_cast<UCurveBase&>(Of)))
	{
		Curves.Add(&One);
	}
	for (const float* One : AdjustsOf(const_cast<UCurveBase&>(Of)))
	{
		Adjusts.Add(*One);
	}
}

bool FPurrCurve::IsOne(const UScriptStruct* Struct)
{
	return Struct && (Struct == FRichCurve::StaticStruct() || Struct == FRuntimeFloatCurve::StaticStruct() || Struct == FRuntimeVectorCurve::StaticStruct()
		|| Struct == FRuntimeCurveLinearColor::StaticStruct());
}

bool FPurrCurve::IsNone() const
{
	return !Object && !Curves.ContainsByPredicate([](const FRichCurve* One) { return One->HasAnyData(); });
}

FString FPurrCurve::Drawn() const
{
	TArray<uint8> Bytes;
	FMemoryWriter To(Bytes);
	To << const_cast<TArray<float>&>(Adjusts);
	for (const FRichCurve* One : Curves)
	{
		Pass(To, const_cast<FRichCurve&>(*One)); // Which only a reader changes
	}
	return (Object ? Object->GetClass()->GetPathName() + TEXT("|") + Object->GetName() : FString()) + TEXT(":") + BytesToHex(Bytes.GetData(), Bytes.Num());
}

FPurrCurve::FDrawing FPurrCurve::Read(const FString& Drawn)
{
	FDrawing Out;
	FString Hex;
	TArray<uint8> Bytes;
	if (Drawn.Split(TEXT(":"), &Out.Class, &Hex))
	{
		Bytes.SetNumUninitialized(Hex.Len() / 2);
		HexToBytes(Hex, Bytes.GetData());
		Out.Class.Split(TEXT("|"), &Out.Class, nullptr);
	}
	FMemoryReader From(Bytes);
	From << Out.Adjusts;
	while (!From.AtEnd() && !From.IsError())
	{
		Pass(From, Out.Curves.AddDefaulted_GetRef());
	}
	return Out;
}

void FPurrCurve::Put(const UScriptStruct& Struct, void* Value, const UCurveBase* Asset, TConstArrayView<FRichCurve> Curves)
{
	const auto Set = [](FRichCurve& To, const FRichCurve* From)
	{
		if (!From) To = FRichCurve();
		else if (!(To == *From) || To.DefaultValue != From->DefaultValue) To = *From; // The same one stays, with the memory it has
	};
	const auto At = [Curves](int32 Which) { return Curves.IsValidIndex(Which) ? &Curves[Which] : nullptr; };
	if (&Struct == FRuntimeFloatCurve::StaticStruct())
	{
		FRuntimeFloatCurve& Its = *static_cast<FRuntimeFloatCurve*>(Value);
		Its.ExternalCurve = const_cast<UCurveFloat*>(Cast<UCurveFloat>(Asset));
		if (!Asset) Set(Its.EditorCurveData, At(0));
	}
	else if (&Struct == FRuntimeVectorCurve::StaticStruct())
	{
		FRuntimeVectorCurve& Its = *static_cast<FRuntimeVectorCurve*>(Value);
		Its.ExternalCurve = const_cast<UCurveVector*>(Cast<UCurveVector>(Asset));
		for (int32 i = 0; !Asset && i < 3; i++) Set(Its.VectorCurves[i], At(i));
	}
	else if (&Struct == FRuntimeCurveLinearColor::StaticStruct())
	{
		FRuntimeCurveLinearColor& Its = *static_cast<FRuntimeCurveLinearColor*>(Value);
		Its.ExternalCurve = const_cast<UCurveLinearColor*>(Cast<UCurveLinearColor>(Asset));
		for (int32 i = 0; !Asset && i < 4; i++) Set(Its.ColorCurves[i], At(i));
	}
	else
	{
		const UCurveFloat* Float = Cast<UCurveFloat>(Asset);
		Set(*static_cast<FRichCurve*>(Value), Float ? &Float->FloatCurve : At(0));
	}
}

UCurveBase* FPurrCurve::Make(const UClass& Class, const FDrawing& Drawn)
{
	UCurveBase* Made = Class.IsChildOf(UCurveBase::StaticClass()) && !Class.HasAnyClassFlags(CLASS_Abstract) ? NewObject<UCurveBase>(GetTransientPackage(), &Class) : nullptr;
	if (Made)
	{
		const TArrayView<FRichCurve> Its = CurvesOf(*Made);
		for (int32 i = 0; i < Its.Num() && i < Drawn.Curves.Num(); i++)
		{
			Its[i] = Drawn.Curves[i];
		}
		const TArray<float*, TInlineAllocator<7>> Adjusted = AdjustsOf(*Made);
		for (int32 i = 0; i < Adjusted.Num() && i < Drawn.Adjusts.Num(); i++)
		{
			*Adjusted[i] = Drawn.Adjusts[i];
		}
	}
	return Made;
}
