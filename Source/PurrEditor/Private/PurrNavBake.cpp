#include "PurrNavBake.h"

#include "AI/NavigationSystemConfig.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Detour/DetourCommon.h"
#include "Detour/DetourNavMesh.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/EngineVersionComparison.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "NavAreas/NavArea.h"
#include "NavAreas/NavArea_Default.h"
#include "NavAreas/NavArea_Null.h"
#include "NavMesh/RecastHelpers.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavMesh/RecastNavMeshDataChunk.h"
#include "NavigationSystem.h"
#include "PurrCuts.h"
#include "PurrNames.h"
#include "PurrPathFollowing.h"
#include "PurrText.h"
#include "SourceCodeNavigation.h"
#include "UObject/UObjectIterator.h"
#include "WorldPartition/NavigationData/NavigationDataChunkActor.h"

using namespace PurrText;

namespace
{
	constexpr int32 MaxAreas = 32; // An AreaMask has a bit for each

	FString Quoted(const FString& Is)
	{
		return TEXT("\"") + Is.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")) + TEXT("\"");
	}

	TArray<uint8> Utf8(const FString& Is)
	{
		const FTCHARToUTF8 Bytes(*Is);
		return TArray<uint8>(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length());
	}

	// The agent that who names none is: the level's own choice, or the first in Project Settings > Navigation System
	FName FirstAgent(const UWorld& Level)
	{
		if (const UNavigationSystemV1* Its = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&Level))
		{
			return Its->GetDefaultSupportedAgentConfig().Name;
		}
		const AWorldSettings* Settings = Level.GetWorldSettings();
		const UNavigationSystemConfig* Own = Settings ? Settings->GetNavigationSystemConfig() : nullptr;
		const TArray<FNavDataConfig>& Agents = GetDefault<UNavigationSystemV1>()->GetSupportedAgents();
		FName First;
		for (int32 i = 0; i < Agents.Num(); i++)
		{
			if (Own && !Own->SupportedAgentsMask.Contains(i))
			{
				continue;
			}
			if (Own && Agents[i].Name == Own->DefaultAgentName)
			{
				return Agents[i].Name;
			}
			First = First.IsNone() ? Agents[i].Name : First;
		}
		return First.IsNone() ? UNavigationSystemV1::GetDefaultSupportedAgent().Name : First;
	}

	// A tile in a NavMesh of its own: one that a sublevel or a World Partition's cell holds, and that Unreal hasn't put in the
	// level's yet, as a level that no editor has open has no navigation system to. The level's NavMesh stays as it is
	struct FLoneTile
	{
		FLoneTile(const dtNavMeshParams& Params, const FRecastTileData& Tile) : Its(dtAllocNavMesh())
		{
			dtNavMeshParams One = Params;
			One.maxTiles = 1;
			uint8* Data = static_cast<uint8*>(dtAlloc(Tile.TileDataSize, DT_ALLOC_PERM_TILE_DATA)); // A NavMesh writes in its tiles
			FMemory::Memcpy(Data, Tile.TileRawData->RawData, Tile.TileDataSize);
			if (dtStatusFailed(Its->init(&One)) || dtStatusFailed(Its->addTile(Data, Tile.TileDataSize, DT_TILE_FREE_DATA, 0, nullptr)))
			{
				dtFree(Data, DT_ALLOC_PERM_TILE_DATA);
			}
		}
		~FLoneTile()
		{
			dtFreeNavMesh(Its);
		}
		UE_NONCOPYABLE(FLoneTile);

		const dtNavMesh& Get() const
		{
			return *Its;
		}

	private:
		dtNavMesh* Its;
	};
}

FPurrNavBake::FPurrNavBake(TConstArrayView<FString> Fields)
{
	for (const FString& Line : Fields)
	{
		TArray<FString> Words;
		const int32 Count = Line.ParseIntoArray(Words, TEXT("\t"), false);
		if (Count == 6 && Words[0] == TEXT("navigation"))
		{
			if (Words[2] != TEXT("any")) // Which one, the match alone knows
			{
				Asks.Add({ Words[1], Words[3], Words[4], Words[5] });
			}
		}
		else if (Count == 4 && Words[0] == TEXT("navarea"))
		{
			Named.Add({ Words[1], Words[2], Words[3] });
		}
		else if (Count == 4 && Words[0] == TEXT("navclass"))
		{
			Classes.Add({ Words[1], Words[2], Words[3] });
		}
		else if (Count == 2 && Words[0] == TEXT("navground"))
		{
			Grounds.Add(Words[1]);
		}
		else if (Count == 3 && Words[0] == TEXT("spawns"))
		{
			Spawns.Add(Words[1], TEXT("Class_") + Words[2]); // As the level's writer names a prefab
		}
	}
	bObstacles = Fields.Contains(TEXT("obstacles"));
	bCosts = Fields.Contains(TEXT("navcosts"));
	bAgents = Fields.Contains(TEXT("navagents"));
}

static FString PackageOf(const UWorld& Level)
{
	return UWorld::RemovePIEPrefix(Level.GetOutermost()->GetName());
}

int32 FPurrNavBake::AgentsHere(const UWorld* Level) const
{
	const FString Package = Level ? PackageOf(*Level) : FString();
	const TArray<FNavDataConfig>& Agents = GetDefault<UNavigationSystemV1>()->GetSupportedAgents();
	int32 Out = 0;
	for (int32 i = 0; i < FMath::Max(Agents.Num(), 1); i++)
	{
		const FString Name = (Agents.IsValidIndex(i) ? Agents[i].Name : First).ToString();
		const bool bCode = !Level && Grounds.Num() && AgentName(FName(*Name)).IsEmpty(); // What code gives is the first's
		Out |= bCode || All.ContainsByPredicate([&](const FMesh& One) { return One.Agent == Name && (!Level || One.Package == Package); }) ? 1 << i : 0;
	}
	return Out;
}

const FPurrNavBake::FMesh* FPurrNavBake::MeshOf(const UWorld& Level, FName Agent) const
{
	return All.FindByPredicate([Package = PackageOf(Level), Name = Agent.ToString()](const FMesh& One) { return One.Agent == Name && One.Package == Package; });
}

double FPurrNavBake::StepOf(const UWorld& Level, FName Agent) const
{
	const FMesh* Mesh = MeshOf(Level, Agent);
	return Mesh ? Mesh->Step * 100 : 0;
}

FPurrNavBake::FNear FPurrNavBake::Near(const UWorld& Level, FName Agent, const FVector& At, double Reach, double Rise, double Falls) const
{
	FNear Out;
	double Least = UE_BIG_NUMBER; // How far it is from being joined
	const FMesh* Mesh = MeshOf(Level, Agent);
	for (int32 i = 0; Mesh && i + 2 < Mesh->Corners.Num(); i += 3)
	{
		const FVector &A = Mesh->Points[Mesh->Corners[i]], &B = Mesh->Points[Mesh->Corners[i + 1]], &C = Mesh->Points[Mesh->Corners[i + 2]];
		const double Within = Least + Reach;
		if (FMath::Min3(A.X, B.X, C.X) > At.X + Within || FMath::Max3(A.X, B.X, C.X) < At.X - Within || FMath::Min3(A.Y, B.Y, C.Y) > At.Y + Within || FMath::Max3(A.Y, B.Y, C.Y) < At.Y - Within)
		{
			continue;
		}
		const FVector Flat(At.X, At.Y, 0), Point = FMath::ClosestPointOnTriangleToPoint(Flat, FVector(A.X, A.Y, 0), FVector(B.X, B.Y, 0), FVector(C.X, C.Y, 0));
		const double Aside = FVector::Dist2D(Flat, Point);
		const FVector Normal = FVector::CrossProduct(B - A, C - A);
		const double Under = At.Z - (FMath::Abs(Normal.Z) < UE_SMALL_NUMBER ? A.Z : A.Z - (Normal.X * (Point.X - A.X) + Normal.Y * (Point.Y - A.Y)) / Normal.Z);
		const double Miss = FMath::Max(Aside - Reach, 0.0) + FMath::Max3(-Under - Rise, Under - Rise - Falls, 0.0);
		if (Miss < Least || (Miss == Least && FMath::Abs(Under) < FMath::Abs(Out.Under)))
		{
			Least = Miss;
			Out = { Aside, Under, Miss <= 1 }; // Its own ground is as Unreal had it to a centimeter
		}
	}
	return Out;
}

void FPurrNavBake::Has(const UWorld& Level, const FVector& From, const FVector& To)
{
	Own.Add({ PackageOf(Level), From, To });
}

bool FPurrNavBake::IsBaked(const FMesh& Mesh, const FLink& Link) const
{
	if (Link.Smart)
	{
		return !Smart.Contains(Link.Smart);
	}
	// Unreal has turned one round that goes from right to left, and set its ends down on the ground
	return !Own.ContainsByPredicate([&](const FOwn& One)
	{
		return One.Package == Mesh.Package && ((FVector::Dist2D(One.From, Link.From) < 1 && FVector::Dist2D(One.To, Link.To) < 1) || (FVector::Dist2D(One.From, Link.To) < 1 && FVector::Dist2D(One.To, Link.From) < 1))
			&& FMath::Max(One.From.Z, One.To.Z) > FMath::Max(Link.From.Z, Link.To.Z) - 1;
	});
}

bool FPurrNavBake::HasLinks(bool bSmart) const
{
	return All.ContainsByPredicate([&](const FMesh& Mesh) { return Mesh.Links.ContainsByPredicate([&](const FLink& One) { return IsBaked(Mesh, One) && (One.Smart || !bSmart); }); });
}

FPurrNavBake::FReach FPurrNavBake::Reach(const bool bAnyone) const
{
	FReach Out;
	TArray<FString> Next = { FString() };
	if (bAnyone)
	{
		Spawns.MultiFind(TEXT("*"), Next);
	}
	while (Next.Num())
	{
		const FString One = Next.Pop();
		bool bHad = false;
		Out.Held.Add(One, &bHad);
		const FHeld* Its = bHad ? nullptr : Held.Find(One);
		if (!Its)
		{
			continue;
		}
		Next.Append(Its->Names.Array());
		for (const FString& Class : Its->Classes)
		{
			Out.Classes.Add(Class);
			Spawns.MultiFind(Class, Next);
		}
	}
	return Out;
}

void FPurrNavBake::Walks(const UPurrPathFollowing& Path, const UObject& In, const FString& Called)
{
	const FString Agent = Path.Agent.IsNone() ? FString() : Path.Agent.ToString();
	if (Walkers.ContainsByPredicate([this, &Agent](const FWalker& One) { return One.Whose == Writing && One.Agent == Agent; })) // Who's first says it for the rest
	{
		return;
	}
	const UClass* Class = Cast<UClass>(&In);
	const AActor* Actor = Cast<AActor>(&In); // A World Partition's has a package of its own
	const FString Package = UWorld::RemovePIEPrefix((Actor ? Actor->GetLevel()->GetOutermost() : In.GetOutermost())->GetName());
	FString File;
	if (!(Class && Class->HasAnyClassFlags(CLASS_Native) ? FSourceCodeNavigation::FindClassHeaderPath(Class, File)
		: FPackageName::TryConvertLongPackageNameToFilename(Package, File, Class ? FPackageName::GetAssetPackageExtension() : FPackageName::GetMapPackageExtension())))
	{
		File = Package;
	}
	Walkers.Add({ Writing, Agent, Called + TEXT(" has a Purr Path Following that"), FPaths::ConvertRelativePathToFull(File) + TEXT(":0") });
}

FString FPurrNavBake::NumberOf(const UClass* Area)
{
	if (!Area || Area == UNavArea_Null::StaticClass())
	{
		return Area ? TEXT("-1") : TEXT("0");
	}
	Used.AddUnique(Area);
	return TEXT("UnrealNavClass_") + Purr::AreaName(*Area);
}

FString FPurrNavBake::Of(UWorld* Level, bool bStreamed)
{
	const FString Package = UWorld::RemovePIEPrefix(Level->GetOutermost()->GetName());
	if (const FString* Had = Made.Find(Package))
	{
		return *Had;
	}
	TMap<FName, ARecastNavMesh*> Its; // Unreal walks one for each agent: the level's own before a sublevel's
	for (TActorIterator<ARecastNavMesh> Nav(Level); Nav; ++Nav)
	{
		ARecastNavMesh*& One = Its.FindOrAdd(Nav->GetConfig().Name);
		One = !One || Nav->GetLevel()->IsPersistentLevel() ? *Nav : One;
	}
	Its.KeySort(FNameLexicalLess());
	const FName Its1st = FirstAgent(*Level);
	First = First.IsNone() ? Its1st : First;
	const FString Short = FPackageName::GetShortName(Package);
	TArray<FString> Surfaces;
	for (const TPair<FName, ARecastNavMesh*>& One : Its)
	{
		FMesh Mesh;
		Mesh.Agent = One.Key.ToString();
		Mesh.Called = One.Value->GetName() + TEXT(" of ") + Short;
		Mesh.Package = Package;
		Mesh.bFirst = One.Key == Its1st;
		Read(*One.Value, *Level, Mesh);
		if (Mesh.Corners.Num())
		{
			Mesh.Name = FString::Printf(TEXT("Nav_%s_%s_%08x"), *Purr::CodeName(Short), *Purr::CodeName(Mesh.Agent), uint32(Purr::NameHash(Package + TEXT("|") + Mesh.Agent)));
			int32 Mode = Purr::CutBy(*One.Value);
			if (const int32* Main = bStreamed ? Modes.Find(Mesh.Agent) : nullptr)
			{
				Mode = *Main;
			}
			else if (!bStreamed)
			{
				Modes.Add(Mesh.Agent, Mode);
			}
			Cut |= Mode;
			if (!Mode)
			{
				Still.FindOrAdd(Package).Add(Mesh.Called);
			}
			Surfaces.Add(TEXT("Navigation.Surface { baked = Navigation.Baked.") + Mesh.Name + (bObstacles ? FString::Printf(TEXT(", cutBy = %d, step = %s"), Mode, *Number(Mesh.Step)) : FString()) + TEXT(" }"));
			All.Add(MoveTemp(Mesh));
		}
	}
	return Made.Add(Package, Surfaces.IsEmpty() ? FString() : TEXT("    Spawn(Navigation.Surfaces { all = [") + FString::Join(Surfaces, TEXT(", ")) + TEXT("] });\n"));
}

// A corner of a polygon's triangles, as a number in its tile: the polygon's own are first, and after them the heights between those
static int32 CornerOf(const dtMeshTile& Tile, int32 Poly, int32 Its)
{
	const int32 Count = Tile.polys[Poly].vertCount;
	return Its < Count ? Tile.polys[Poly].verts[Its] : Tile.header->vertCount + Tile.detailMeshes[Poly].vertBase + Its - Count;
}

static FVector PointOf(const dtMeshTile& Tile, int32 Corner)
{
	const int32 Count = Tile.header->vertCount;
	dtReal At[3];
#if UE_VERSION_OLDER_THAN(5, 8, 0)
	dtVcopy(At, Corner < Count ? &Tile.verts[Corner * 3] : &Tile.detailVerts[(Corner - Count) * 3]);
#else
	(Corner < Count ? Tile.verts[Corner] : Tile.detailVerts[Corner - Count]).toWorld(Tile.header->bmin, At);
#endif
	return Recast2UnrealPoint(At);
}

// The triangles a polygon has its heights by. Of a long and thin one they may lie over each other, which is nothing to Unreal, whose
// ways go by polygons. The match's go by triangles, and three over a side close it: such a polygon is cut anew
static TArray<FIntVector> TrianglesOf(const dtMeshTile& Tile, int32 Poly)
{
	const dtPolyDetail& Detail = Tile.detailMeshes[Poly];
	const int32 Count = Tile.polys[Poly].vertCount;
	TArray<FVector2D> At;
	for (int32 i = 0; i < Count + Detail.vertCount; i++)
	{
		At.Add(FVector2D(PointOf(Tile, CornerOf(Tile, Poly, i))));
	}
	TArray<TPair<double, int32>> Round; // Its corners and the heights along its sides, by how far round they are
	TArray<int32> Inside;               // The others, which Unreal keeps meters away from the sides
	for (int32 i = 0; i < At.Num(); i++)
	{
		double Nearest = i < Count ? 0 : 10, Along = i < Count ? i : -1;
		for (int32 Side = 0; Side < Count && i >= Count; Side++)
		{
			const FVector2D From = At[Side], Way = At[(Side + 1) % Count] - From;
			const double Part = FMath::Clamp(FVector2D::DotProduct(At[i] - From, Way) / FMath::Max(Way.SizeSquared(), UE_DOUBLE_SMALL_NUMBER), 0.0, 1.0);
			if (const double Away = FVector2D::Distance(At[i], From + Way * Part); Away < Nearest)
			{
				Nearest = Away;
				Along = Side + Part;
			}
		}
		if (Along < 0)
		{
			Inside.Add(i);
		}
		else
		{
			Round.Emplace(Along, i);
		}
	}
	Round.Sort();
	TArray<FIntVector> Out;
	TSet<FIntPoint> Sides;
	bool bWhole = true; // Each side of its own once, and each between two triangles once either way
	for (int32 i = Detail.triBase; i < int32(Detail.triBase + Detail.triCount); i++)
	{
		const unsigned char* Its = &Tile.detailTris[i * 4];
		Out.Emplace(Its[0], Its[1], Its[2]);
		for (int32 k = 0; k < 3; k++)
		{
			bool bHad = false;
			Sides.Add(FIntPoint(Its[k], Its[(k + 1) % 3]), &bHad);
			bWhole &= !bHad;
		}
	}
	double Size = 0;
	for (int32 i = 0; i < Round.Num(); i++)
	{
		const int32 From = Round[i].Value, To = Round[(i + 1) % Round.Num()].Value;
		bWhole &= Sides.Remove(FIntPoint(From, To)) > 0;
		Size += FVector2D::CrossProduct(At[From] - At[0], At[To] - At[0]);
	}
	for (const FIntPoint& Side : Sides)
	{
		bWhole &= Sides.Contains(FIntPoint(Side.Y, Side.X));
	}
	if (bWhole || Round.Num() < 3)
	{
		return Out;
	}
	Out.Reset();
	const auto Within = [&At, Size](int32 From, int32 To, int32 Which) // How far a point is on the polygon's side of a line
	{
		return FMath::Sign(Size) * FVector2D::CrossProduct(At[To] - At[From], At[Which] - At[From]) / FMath::Max(FVector2D::Distance(At[From], At[To]), UE_DOUBLE_SMALL_NUMBER);
	};
	while (Round.Num() > 3) // The corner whose cut goes farthest from every other
	{
		const int32 Left = Round.Num();
		FIntVector Best = FIntVector::ZeroValue;
		int32 Which = 0;
		double Most = -UE_BIG_NUMBER;
		for (int32 i = 0; i < Left; i++)
		{
			const FIntVector One(Round[(i + Left - 1) % Left].Value, Round[i].Value, Round[(i + 1) % Left].Value);
			double Least = -Within(One.X, One.Z, One.Y);
			for (const TPair<double, int32>& Other : Round)
			{
				Least = Other.Value == One.X || Other.Value == One.Y || Other.Value == One.Z ? Least : FMath::Min(Least, Within(One.X, One.Z, Other.Value));
			}
			if (Least > Most)
			{
				Most = Least;
				Best = One;
				Which = i;
			}
		}
		Out.Add(Best);
		Round.RemoveAt(Which);
	}
	Out.Emplace(Round[0].Value, Round[1].Value, Round[2].Value);
	for (const int32 Point : Inside) // Each parts the triangle it's in
	{
		int32 In = 0;
		double Most = -UE_BIG_NUMBER;
		for (int32 i = 0; i < Out.Num(); i++)
		{
			const FIntVector& One = Out[i];
			if (const double Least = FMath::Min3(Within(One.X, One.Y, Point), Within(One.Y, One.Z, Point), Within(One.Z, One.X, Point)); Least > Most)
			{
				Most = Least;
				In = i;
			}
		}
		const FIntVector One = Out[In];
		Out[In].Z = Point;
		Out.Emplace(One.Y, One.Z, Point);
		Out.Emplace(One.Z, One.X, Point);
	}
	return Out;
}

void FPurrNavBake::Read(ARecastNavMesh& Nav, const UWorld& Level, FMesh& Out)
{
	Nav.EnsureBuildCompletion(); // What the editor is at work on, as after a wall was moved
	const dtNavMesh* Mesh = Nav.GetRecastMesh();
	if (!Mesh)
	{
		return;
	}
	Out.Step = Nav.GetAgentMaxStepHeight(ENavigationDataResolution::Default) / 100;
	const UNavigationSystemV1* const System = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&Level);
	const bool bAnyHeight = (System ? System : GetDefault<UNavigationSystemV1>())->bSkipAgentHeightCheckWhenPickingNavData;
	Out.Radius = Nav.GetConfig().AgentRadius / 100;
	Out.Height = bAnyHeight ? 0 : Nav.GetConfig().AgentHeight / 100;
	TMap<FIntVector, const dtMeshTile*> Tiles;
	const auto Add = [&Tiles](const dtNavMesh& Of)
	{
		for (int32 i = 0; i < Of.getMaxTiles(); i++)
		{
			const dtMeshTile* Tile = Of.getTile(i);
			if (const dtMeshHeader* Head = Tile ? Tile->header : nullptr)
			{
				Tiles.FindOrAdd(FIntVector(Head->x, Head->y, Head->layer), Tile); // Cells side by side both have those between them
			}
		}
	};
	Add(*Mesh);
	TSet<FIntPoint> There; // What the editor has there is as new as what's saved, or newer
	for (const TPair<FIntVector, const dtMeshTile*>& One : Tiles)
	{
		There.Add(FIntPoint(One.Key.X, One.Key.Y));
	}
	TArray<TUniquePtr<FLoneTile>> Lone;
	const auto Take = [&](const auto& Chunks)
	{
		for (const UNavigationDataChunk* Chunk : Chunks)
		{
			const URecastNavMeshDataChunk* One = Cast<URecastNavMeshDataChunk>(Chunk);
			if (!One || One->NavigationDataName != Nav.GetFName())
			{
				continue;
			}
			for (const FRecastTileData& Tile : One->GetTiles())
			{
				// Where it is, its data alone always knows: Unreal's own numbers are 0 until it's in a NavMesh
				const dtMeshHeader* Head = Tile.TileRawData ? reinterpret_cast<const dtMeshHeader*>(Tile.TileRawData->RawData) : nullptr;
				if (!Tile.bAttached && Head && Head->version == DT_NAVMESH_VERSION && !There.Contains(FIntPoint(Head->x, Head->y)))
				{
					Add(Lone.Add_GetRef(MakeUnique<FLoneTile>(*Mesh->getParams(), Tile))->Get());
				}
			}
		}
	};
	for (const ULevel* One : Level.GetLevels())
	{
		if (One && !One->IsPersistentLevel())
		{
			Take(One->NavDataChunks);
		}
	}
	for (TActorIterator<ANavigationDataChunkActor> Cell(&Level); Cell; ++Cell)
	{
		Take(Cell->GetNavDataChunk());
	}
	// By where they are: which was built last is no part of the match
	Tiles.KeySort([](const FIntVector& A, const FIntVector& B) { return A.X != B.X ? A.X < B.X : A.Y != B.Y ? A.Y < B.Y : A.Z < B.Z; });
	TMap<int32, const UClass*> Areas; // None: nobody walks there
	const auto AreaIn = [&](int32 Which)
	{
		if (!Areas.Contains(Which))
		{
			const UClass* Class = AreaOf(Nav, Which, Out.Called);
			Areas.Add(Which, Class && Class->GetDefaultObject<UNavArea>()->GetAreaFlags() ? Class : nullptr); // No filter of Unreal's lets anyone on one with no flag
		}
		return Areas[Which];
	};
	for (const TPair<FIntVector, const dtMeshTile*>& One : Tiles)
	{
		const dtMeshTile& Tile = *One.Value;
		const dtMeshHeader& Head = *Tile.header;
		TMap<int32, int32> Points; // Its polygons' corners, and after them the heights between those
		for (int32 i = 0; i < Head.polyCount; i++)
		{
			const dtPoly& Poly = Tile.polys[i];
			if (Poly.getType() != DT_POLYTYPE_GROUND)
			{
				continue;
			}
			const UClass* Area = AreaIn(Poly.getArea());
			for (const FIntVector& Triangle : Area ? TrianglesOf(Tile, i) : TArray<FIntVector>())
			{
				for (int32 k = 0; k < 3; k++)
				{
					const int32 Corner = CornerOf(Tile, i, Triangle[k]);
					int32& Point = Points.FindOrAdd(Corner, INDEX_NONE);
					if (Point == INDEX_NONE)
					{
						Point = Out.Points.Add(PointOf(Tile, Corner));
					}
					Out.Corners.Add(Point);
				}
				Out.Areas.Add(Area);
			}
		}
		for (int32 i = 0; i < Head.offMeshConCount; i++) // Each is in the tile it begins in
		{
			const dtOffMeshConnection& Link = Tile.offMeshCons[i];
			const UClass* Area = AreaIn(Tile.polys[Link.poly].getArea());
			if (!Area)
			{
				continue; // As one of a smart link that's off
			}
			// A placed one that goes from right to left has its ends turned round already, and one Unreal made by itself hasn't. Unreal 5.8
			// turns the placed one once more as it's walked, against its arrow and its name: the match goes by those
#if UE_VERSION_OLDER_THAN(5, 8, 0)
			constexpr bool bBack = false; // One goes from its first end to its second there: it can't be said to go back
#else
			const bool bBack = Link.getIsGenerated() && Link.getIsReversed();
#endif
			FLink& Its = Out.Links.AddDefaulted_GetRef();
			Its.From = Recast2UnrealPoint(&Link.pos[bBack ? 3 : 0]);
			Its.To = Recast2UnrealPoint(&Link.pos[bBack ? 0 : 3]);
			Its.Reach = Link.rad;
			Its.Rise = Link.height;
			Its.Area = Area;
			Its.Smart = Link.userId;
			Its.bBothWays = Link.getBiDirectional();
		}
	}
}

// The class of an area's number in a NavMesh. One that no editor has open knows its classes by their names alone
const UClass* FPurrNavBake::AreaOf(const ARecastNavMesh& Nav, int32 Area, const FString& Called)
{
	if (const UClass* Is = Nav.GetAreaClass(Area))
	{
		return Is;
	}
	TArray<FSupportedAreaData> Its;
	Nav.GetSupportedAreas(Its);
	const FSupportedAreaData* Data = Its.FindByPredicate([Area](const FSupportedAreaData& One) { return One.AreaID == Area; });
	if (!Data)
	{
		return UNavArea_Default::StaticClass();
	}
	if (const UClass* Is = FindFirstObject<UClass>(*Data->AreaClassName, EFindFirstObjectOptions::NativeFirst); Is && Is->IsChildOf<UNavArea>())
	{
		return Is;
	}
	FARFilter Blueprints;
	Blueprints.ClassPaths.Add(UBlueprint::StaticClass()->GetClassPathName());
	Blueprints.bRecursiveClasses = true;
	TArray<FAssetData> Found;
	IAssetRegistry::GetChecked().GetAssets(Blueprints, Found);
	for (const FAssetData& One : Found)
	{
		if (One.AssetName.ToString() + TEXT("_C") == Data->AreaClassName)
		{
			if (const UClass* Is = LoadObject<UClass>(nullptr, *(One.GetObjectPathString() + TEXT("_C"))); Is && Is->IsChildOf<UNavArea>())
			{
				return Is;
			}
		}
	}
	const FString Why = FString::Printf(TEXT("%s has ground of the area %s, a class the project hasn't got any more. Open the level, choose Build > Build Paths and save it."), *Called, *Data->AreaClassName);
	if (!Errors.ContainsByPredicate([&Why](const FPurrSaid& One) { return One.Text == Why; }))
	{
		Errors.Emplace(Why);
	}
	bGood = false;
	return nullptr;
}

FString FPurrNavBake::Text()
{
	// Unreal's default first, then by name: an area's number is no matter of which level was read first
	TArray<const UClass*> Areas;
	for (const FMesh& Mesh : All)
	{
		for (const UClass* One : Mesh.Areas)
		{
			if (Areas.IsEmpty() || Areas.Last() != One)
			{
				Areas.AddUnique(One);
			}
		}
		for (const FLink& One : Mesh.Links)
		{
			if (IsBaked(Mesh, One))
			{
				Areas.AddUnique(One.Area);
			}
		}
	}
	// Those the match's Actors and its code may change the ground to, where nothing may be of them yet
	for (const FNamed& One : Classes)
	{
		const UClass* Is = nullptr;
		for (TObjectIterator<UClass> It; It && !Is; ++It)
		{
			Is = It->IsChildOf<UNavArea>() && Purr::AreaName(**It) == One.Area ? *It : nullptr;
		}
		if (Is)
		{
			Used.AddUnique(Is);
			continue;
		}
		Errors.Add(FPurrSaid::Of(One.At, TEXT(""), FString::Printf(TEXT("Unreal has no area class %s, which this names. Build the project in your IDE, and press Play again."), *One.Area)));
		bGood = false;
	}
	TArray<const UClass*> Holes;
	for (const UClass* One : Used)
	{
		if (Purr::IsWalked(One))
		{
			Areas.AddUnique(UNavArea_Default::StaticClass()); // Code's own ground is of the first
			Areas.AddUnique(One);
		}
		else if (One != UNavArea_Null::StaticClass())
		{
			Holes.Add(One);
		}
	}
	Holes.Sort([](const UClass& A, const UClass& B) { return A.GetPathName() < B.GetPathName(); });
	Areas.Sort([](const UClass& A, const UClass& B)
	{
		const bool bA = &A == UNavArea_Default::StaticClass(), bB = &B == UNavArea_Default::StaticClass();
		return bA != bB ? bA : A.GetPathName() < B.GetPathName();
	});
	if (Areas.Num() > MaxAreas)
	{
		Errors.Emplace(FString::Printf(TEXT("The match's NavMeshes have ground of %d area classes, and an Area Mask tells %d apart. Use fewer in its Nav Modifiers and Dynamic Obstacles, and build paths again."), Areas.Num(), MaxAreas));
		bGood = false;
	}
	const FReach Sure = Reach(false), Maybe = Reach(true);
	auto MayBe = [&Maybe](const FString& Class) { return Class == TEXT("*") || Maybe.Classes.Contains(Class); };
	FString Out;
	const auto Numbers = [&Out, this](const UClass* One, int32 Is)
	{
		if (Used.Contains(One))
		{
			Out += FString::Printf(TEXT("const int UnrealNavClass_%s = %d;\n"), *Purr::AreaName(*One), Is);
			Lines.Add(FString::Printf(TEXT("navnumber\t%d\t%s"), Is, *One->GetPathName()));
		}
	};
	for (int32 i = 0; i < Areas.Num(); i++)
	{
		Numbers(Areas[i], i + 1);
	}
	for (int32 i = 0; i < Holes.Num(); i++)
	{
		Numbers(Holes[i], -2 - i);
	}
	TSet<FString> Written;
	for (const FNamed& One : Named)
	{
		const int32 Is = Areas.IndexOfByPredicate([&One](const UClass* Class) { return Purr::AreaName(*Class) == One.Area; });
		if (Is == INDEX_NONE && All.Num() && MayBe(One.Class))
		{
			Errors.Add(FPurrSaid::Of(One.At, TEXT("PUE0089"), FString::Printf(TEXT("none of the match's baked ground is %s, so its mask has nothing in it. Put a Nav Modifier Volume with that Area Class where it belongs, choose Build > Build Paths and save the level"), *One.Area), false));
		}
		bool bHad = false;
		Written.Add(One.Area, &bHad);
		if (!bHad)
		{
			Out += FString::Printf(TEXT("const int UnrealNavArea_%s = 0x%X;\n"), *One.Area, Is == INDEX_NONE ? 0u : 1u << Is);
		}
	}
	TArray<FString> Costs, Entering;
	bool bAnyCost = false, bEntering = false;
	for (const UClass* One : Areas)
	{
		UNavArea* Area = One->GetDefaultObject<UNavArea>();
		const double Cost = Area->DefaultCost, Enters = Area->GetFixedAreaEnteringCost();
		Costs.Add(Number(FMath::Max(Cost, 0.001))); // One that costs nothing is far cheaper than any other
		Entering.Add(Number(FMath::Max(Enters, 0.0) / 100)); // By the centimeter in Unreal, and by the meter here
		bAnyCost |= Cost != 1;
		bEntering |= Enters > 0;
	}
	if (bCosts)
	{
		Out += TEXT("List<float> UnrealNavCosts() { return [") + (bAnyCost ? FString::Join(Costs, TEXT(", ")) : FString()) + TEXT("]; }\nList<float> UnrealNavEntering() { return [") + (bEntering ? FString::Join(Entering, TEXT(", ")) : FString()) + TEXT("]; }\n");
	}
	if (bAgents)
	{
		TArray<FString> Names;
		for (const FNavDataConfig& Agent : GetDefault<UNavigationSystemV1>()->GetSupportedAgents())
		{
			Names.Add(Quoted(AgentName(Agent.Name)));
		}
		Out += FString::Printf(TEXT("List<string> UnrealNavAgents() { return [%s]; }\nint UnrealNavAgentsHere() { return %d; }\n"), Names.Num() ? *FString::Join(Names, TEXT(", ")) : TEXT("\"\""), AgentsHere());
	}
	TArray<FString> Rows, Asked;
	for (const FMesh& Mesh : All)
	{
		TStringBuilder<4096> Points, Corners, Its;
		for (const FVector& At : Mesh.Points) // y is up there, and a meter is 1
		{
			Points.Appendf(TEXT("%s%.9g,%.9g,%.9g"), Points.Len() ? TEXT(",") : TEXT(""), float(At.X / 100), float(At.Z / 100), float(At.Y / 100));
		}
		for (const int32 One : Mesh.Corners)
		{
			Corners.Appendf(TEXT("%s%d"), Corners.Len() ? TEXT(",") : TEXT(""), One);
		}
		for (const UClass* One : Mesh.Areas)
		{
			Its.Appendf(TEXT("%s%d"), Its.Len() ? TEXT(",") : TEXT(""), Areas.IndexOfByKey(One));
		}
		FString Row = FString::Printf(TEXT("{ \"name\": %s, \"called\": %s, \"agent\": %s, "), *Quoted(Mesh.Name), *Quoted(Mesh.Called), *Quoted(Mesh.Agent));
		Row += (Mesh.bFirst ? TEXT("\"first\": true, ") : TEXT("")) + FString::Printf(TEXT("\"radius\": %s, \"height\": %s, \"step\": %s"), *Number(Mesh.Radius), *Number(Mesh.Height), *Number(Mesh.Step));
		Row += bAnyCost ? TEXT(", \"costs\": [") + FString::Join(Costs, TEXT(", ")) + TEXT("]") : FString();
		Row += bEntering ? TEXT(", \"entering\": [") + FString::Join(Entering, TEXT(", ")) + TEXT("]") : FString();
		Row += FString(TEXT(",\n\"vertices\": [")) + Points.ToView() + TEXT("],\n\"indices\": [") + Corners.ToView() + TEXT("]");
		Row += Areas.Num() > 1 ? FString(TEXT(",\n\"areas\": [")) + Its.ToView() + TEXT("]") : FString();
		TArray<FString> Links;
		for (const FLink& One : Mesh.Links)
		{
			if (IsBaked(Mesh, One))
			{
				const int32 Area = Areas.IndexOfByKey(One.Area);
				FString Link = FString::Printf(TEXT("{ \"start\": [%.9g, %.9g, %.9g], \"end\": [%.9g, %.9g, %.9g], \"area\": %d, \"mask\": %d, \"reach\": %s, \"rise\": %s"), float(One.From.X / 100), float(One.From.Z / 100), float(One.From.Y / 100),
					float(One.To.X / 100), float(One.To.Z / 100), float(One.To.Y / 100), Area, int32(1u << Area), *Number(One.Reach / 100), *Number(One.Rise / 100));
				Links.Add(Link + (One.bBothWays ? TEXT("") : TEXT(", \"bothWays\": false")) + (One.Smart ? TEXT(", \"smart\": true }") : TEXT(" }")));
			}
		}
		Row += Links.Num() ? TEXT(",\n\"links\": [\n") + FString::Join(Links, TEXT(",\n")) + TEXT("\n]") : FString();
		Rows.Add(Row + TEXT(" }"));
	}
	FString Map; // Where each is asked, as a line more above it makes nothing again
	auto Ask = [&Asked, &Map](const FString& Agent, const FString& Said, const FString& At, const bool bWalks, const bool bAnyone)
	{
		FString Path, Line;
		if (At.Split(TEXT(":"), &Path, &Line, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
		{
			Asked.Add(FString::Printf(TEXT("{ \"agent\": %s, \"said\": %s, \"at\": %d%s%s }"), *Quoted(Agent), *Quoted(Said), Asked.Num() + 1,
				bWalks ? TEXT(", \"walks\": true") : TEXT(""), bAnyone ? TEXT(", \"anyone\": true") : TEXT("")));
			Map += FString::Printf(TEXT("%d\t%s\t%s\t1\n"), Asked.Num(), *Path, *Line);
		}
	};
	for (const FAsk& One : Asks)
	{
		if (MayBe(One.Class))
		{
			Ask(One.Agent, One.Said, One.At, false, !Sure.Classes.Contains(One.Class));
		}
	}
	TSet<FString> Walked; // Its agents: the first of each says it for the rest, one that's surely there before one that may be
	for (const bool bSure : { true, false })
	{
		for (const FWalker& One : Walkers)
		{
			if ((bSure ? Sure : Maybe).Held.Contains(One.Whose) && !Walked.Contains(One.Agent))
			{
				Walked.Add(One.Agent);
				Ask(One.Agent, One.Said, One.At, true, !bSure);
			}
		}
	}
	const FString Whole = TEXT("{ \"purrbake\": 1, \"host\": \"unreal\", \"navmeshes\": {\n\"meshes\": [\n") + FString::Join(Rows, TEXT(",\n")) + TEXT("\n],\n\"asks\": [\n") + FString::Join(Asked, TEXT(",\n")) + TEXT("\n]") + (Grounds.ContainsByPredicate(MayBe) ? TEXT(", \"ground\": true") : TEXT("")) + TEXT(" } }\n");
	Files.Add(TEXT("navmeshes.purrbake"), Utf8(Whole));
	Files.Add(TEXT("navmeshes.purrbake.map"), Utf8(Map));
	return Out;
}
