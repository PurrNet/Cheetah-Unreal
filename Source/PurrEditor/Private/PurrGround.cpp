#include "PurrGround.h"

#include "LandscapeDataAccess.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeProxy.h"

namespace
{
	constexpr int32 MostQuads = 2048; // Along a side of one field (BOX3D_HEIGHTS, packages/box3d/box3d_limits.h: 2049 by 2049 heights)

	template <typename T>
	void Put(TArray<uint8>& Out, T Value)
	{
		Out.Append(reinterpret_cast<const uint8*>(&Value), sizeof Value);
	}

	// Its, whose cells are from Min to Max
	FPurrGround Field(const TArray<const FPurrGroundPart*>& Its, FIntPoint Min, FIntPoint Max)
	{
		const FPurrGroundPart& First = *Its[0];
		const int32 Quads = First.Quads, Side = Quads + 1;
		const double Step = double(First.Span) / Quads; // No whole number of them where the collision is coarser
		const int32 Columns = (Max.X - Min.X + 1) * Quads + 1, Rows = (Max.Y - Min.Y + 1) * Quads + 1;
		const FVector Scale = First.Place.GetScale3D();
		FPurrGround Out;
		Out.Has = First.Has;
		Out.Low = TNumericLimits<double>::Max();
		Out.High = -Out.Low;
		TArray<float> Heights;
		Heights.SetNumZeroed(Columns * Rows);
		TArray<uint8> Holes;
		Holes.Init(1, (Columns - 1) * (Rows - 1)); // Where the Landscape has no component
		// The field stands along its y, so its rows go along the Landscape's -y, from its far edge
		for (const FPurrGroundPart* Part : Its)
		{
			const FIntPoint At = (Part->Cell - Min) * Quads;
			for (int32 Y = 0; Y < Side; Y++)
			{
				for (int32 X = 0; X < Side; X++)
				{
					const double Height = LandscapeDataAccess::GetLocalHeight(Part->Heights[X + Y * Side]) * Scale.Z;
					Out.Low = FMath::Min(Out.Low, Height);
					Out.High = FMath::Max(Out.High, Height);
					Heights[At.X + X + (Rows - 1 - At.Y - Y) * Columns] = float(Height);
					if (X < Quads && Y < Quads)
					{
						Holes[At.X + X + (Rows - 2 - At.Y - Y) * (Columns - 1)] = Part->Holes.Num() ? Part->Holes[X + Y * Quads] : 0;
					}
				}
			}
		}
		if (!Holes.Contains(1))
		{
			Holes.Empty();
		}
		Out.Data.Append(reinterpret_cast<const uint8*>("PURRTERR"), 8);
		Put(Out.Data, uint32(2));
		Put(Out.Data, uint32(Columns));
		Put(Out.Data, uint32(Rows));
		Put(Out.Data, uint32(Holes.Num()));
		Put(Out.Data, float(Step * Scale.X));
		Put(Out.Data, 1.0f);
		Put(Out.Data, float(Step * Scale.Y));
		Out.Data.Append(reinterpret_cast<const uint8*>(Heights.GetData()), Heights.Num() * sizeof(float));
		Out.Data.Append(Holes);
		Out.Place = FTransform(First.Place.GetRotation() * FQuat(FVector(1, 0, 0), UE_HALF_PI),
			First.Place.TransformPosition(FVector((Min.X - First.Cell.X) * First.Span, (Max.Y + 1 - First.Cell.Y) * First.Span, 0)));
		return Out;
	}
}

bool FPurrGroundPart::Read(const ULandscapeHeightfieldCollisionComponent* Land, const FString& InHas, FPurrGroundPart& Out, FString& Said)
{
	const ALandscapeProxy* Proxy = Land->GetLandscapeProxy();
	ULandscapeHeightfieldCollisionComponent* Locked = const_cast<ULandscapeHeightfieldCollisionComponent*>(Land);
	const int32 Quads = Land->CollisionSizeQuads, Side = Quads + 1;
	if (!Proxy || Quads < 1 || Quads > MostQuads || Locked->CollisionHeightData.GetElementCount() < Side * Side)
	{
		Said = FString::Printf(TEXT("The match has no ground where %s's %s is, which has no collision heights. In the Landscape mode, under Manage > Resize, apply the sizes it has, which makes them again."),
			Proxy ? *Proxy->GetActorNameOrLabel() : TEXT("a Landscape"), *Land->GetName());
		return false;
	}
	Out.Path = Land->GetPathName();
	Out.Has = InHas;
	Out.Place = Land->GetComponentTransform();
	Out.Quads = Quads;
	const int32 Span = Out.Span = FMath::Max(1, FMath::RoundToInt(Land->CollisionScale * Quads));
	const FIntPoint Base(Land->SectionBaseX, Land->SectionBaseY);
	Out.Cell = FIntPoint(FMath::FloorToInt(double(Base.X) / Span), FMath::FloorToInt(double(Base.Y) / Span));
	// Those of one Landscape, a streamed level's part of it too, that lie on one grid make one field
	const FVector Start = Out.Place.TransformPosition(-FVector(Base.X, Base.Y, 0));
	Out.Of = FString::Printf(TEXT("%s|%d|%d|%s|%s|%s|%s|%s"), *Proxy->GetLandscapeGuid().ToString(), Quads, Span, *(Base - Out.Cell * Span).ToString(),
		*FIntVector(FMath::RoundToInt(Start.X), FMath::RoundToInt(Start.Y), FMath::RoundToInt(Start.Z)).ToString(),
		*Out.Place.GetRotation().Rotator().ToCompactString(), *Out.Place.GetScale3D().ToCompactString(), *Out.Has);
	Out.Heights.Append(static_cast<const uint16*>(Locked->CollisionHeightData.LockReadOnly()), Side * Side);
	Locked->CollisionHeightData.Unlock();
	// A quad is a hole where its corner nearest the start is painted with the Landscape's visibility, as in Unreal's own
	const int32 Unseen = Land->ComponentLayerInfos.IndexOfByKey(ALandscapeProxy::VisibilityLayer);
	if (Unseen != INDEX_NONE && Locked->DominantLayerData.GetElementCount() >= Side * Side)
	{
		const uint8* Layers = static_cast<const uint8*>(Locked->DominantLayerData.LockReadOnly());
		Out.Holes.SetNumUninitialized(Quads * Quads);
		for (int32 Y = 0; Y < Quads; Y++)
		{
			for (int32 X = 0; X < Quads; X++)
			{
				Out.Holes[X + Y * Quads] = Layers[X + Y * Side] == Unseen;
			}
		}
		Locked->DominantLayerData.Unlock();
	}
	return true;
}

TArray<FPurrGround> FPurrGround::Of(TConstArrayView<const FPurrGroundPart*> Parts)
{
	TMap<FString, TArray<const FPurrGroundPart*>> Grids;
	for (const FPurrGroundPart* Part : Parts)
	{
		Grids.FindOrAdd(Part->Of).Add(Part);
	}
	TArray<FPurrGround> Out;
	for (const TPair<FString, TArray<const FPurrGroundPart*>>& Grid : Grids)
	{
		const int32 Most = MostQuads / Grid.Value[0]->Quads; // Components along a side
		FIntPoint First(MAX_int32, MAX_int32);
		for (const FPurrGroundPart* Part : Grid.Value)
		{
			First = First.ComponentMin(Part->Cell);
		}
		TMap<FIntPoint, TArray<const FPurrGroundPart*>> Fields;
		for (const FPurrGroundPart* Part : Grid.Value)
		{
			Fields.FindOrAdd((Part->Cell - First) / Most).Add(Part);
		}
		for (const TPair<FIntPoint, TArray<const FPurrGroundPart*>>& One : Fields)
		{
			FIntPoint Min = One.Value[0]->Cell, Max = Min;
			for (const FPurrGroundPart* Part : One.Value)
			{
				Min = Min.ComponentMin(Part->Cell);
				Max = Max.ComponentMax(Part->Cell);
			}
			Out.Add(Field(One.Value, Min, Max));
		}
	}
	return Out;
}
