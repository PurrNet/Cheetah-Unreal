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
#include "NavMesh/RecastHelpers.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavMesh/RecastNavMeshDataChunk.h"
#include "NavigationSystem.h"
#include "PurrNames.h"
#include "PurrPathFollowing.h"
#include "PurrText.h"
#include "SourceCodeNavigation.h"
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
		else if (Count == 2 && Words[0] == TEXT("navground"))
		{
			Grounds.Add(Words[1]);
		}
	}
}

void FPurrNavBake::Walks(const UPurrPathFollowing& Path, const UObject& In, const FString& Called)
{
	const FString Agent = Path.Agent.IsNone() ? FString() : Path.Agent.ToString();
	if (Asks.ContainsByPredicate([&Agent](const FAsk& One) { return One.bWalks && One.Agent == Agent; })) // Who's first says it for the rest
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
	Asks.Add({ TEXT("*"), Agent, Called + TEXT(" has a Purr Path Following that"), FPaths::ConvertRelativePathToFull(File) + TEXT(":0"), true });
}

FString FPurrNavBake::Of(UWorld* Level)
{
	const FString Package = UWorld::RemovePIEPrefix(Level->GetOutermost()->GetName());
	if (const FString* Had = Lines.Find(Package))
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
	const FName First = FirstAgent(*Level);
	const FString Short = FPackageName::GetShortName(Package);
	TArray<FString> Surfaces;
	for (const TPair<FName, ARecastNavMesh*>& One : Its)
	{
		FMesh Mesh;
		Mesh.Agent = One.Key.ToString();
		Mesh.Called = One.Value->GetName() + TEXT(" of ") + Short;
		Mesh.bFirst = One.Key == First;
		Read(*One.Value, *Level, Mesh);
		if (Mesh.Corners.Num())
		{
			Mesh.Name = FString::Printf(TEXT("Nav_%s_%s_%08x"), *Purr::CodeName(Short), *Purr::CodeName(Mesh.Agent), uint32(Purr::NameHash(Package + TEXT("|") + Mesh.Agent)));
			Surfaces.Add(TEXT("Navigation.Surface { baked = Navigation.Baked.") + Mesh.Name + TEXT(" }"));
			All.Add(MoveTemp(Mesh));
		}
	}
	return Lines.Add(Package, Surfaces.IsEmpty() ? FString() : TEXT("    Spawn(Navigation.Surfaces { all = [") + FString::Join(Surfaces, TEXT(", ")) + TEXT("] });\n"));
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
			if (!Areas.Contains(Poly.getArea()))
			{
				const UClass* Class = AreaOf(Nav, Poly.getArea(), Out.Called);
				Areas.Add(Poly.getArea(), Class && Class->GetDefaultObject<UNavArea>()->GetAreaFlags() ? Class : nullptr); // No filter of Unreal's lets anyone on one with no flag
			}
			const UClass* Area = Areas[Poly.getArea()];
			const dtPolyDetail& Detail = Tile.detailMeshes[i];
			for (int32 Triangle = Detail.triBase; Area && Triangle < Detail.triBase + Detail.triCount; Triangle++)
			{
				for (int32 k = 0; k < 3; k++)
				{
					const int32 Its = Tile.detailTris[Triangle * 4 + k];
					const int32 Corner = Its < Poly.vertCount ? Poly.verts[Its] : Head.vertCount + Detail.vertBase + Its - Poly.vertCount;
					int32& Point = Points.FindOrAdd(Corner, INDEX_NONE);
					if (Point == INDEX_NONE)
					{
						dtReal At[3];
#if UE_VERSION_OLDER_THAN(5, 8, 0)
						dtVcopy(At, Corner < Head.vertCount ? &Tile.verts[Corner * 3] : &Tile.detailVerts[(Corner - Head.vertCount) * 3]);
#else
						(Corner < Head.vertCount ? Tile.verts[Corner] : Tile.detailVerts[Corner - Head.vertCount]).toWorld(Head.bmin, At);
#endif
						Point = Out.Points.Add(Recast2UnrealPoint(At));
					}
					Out.Corners.Add(Point);
				}
				Out.Areas.Add(Area);
			}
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
	}
	Areas.Sort([](const UClass& A, const UClass& B)
	{
		const bool bA = &A == UNavArea_Default::StaticClass(), bB = &B == UNavArea_Default::StaticClass();
		return bA != bB ? bA : A.GetPathName() < B.GetPathName();
	});
	if (Areas.Num() > MaxAreas)
	{
		Errors.Emplace(FString::Printf(TEXT("The match's NavMeshes have ground of %d area classes, and an Area Mask tells %d apart. Use fewer in its Nav Modifiers, and build paths again."), Areas.Num(), MaxAreas));
		bGood = false;
	}
	FString Out;
	TSet<FString> Written;
	for (const FNamed& One : Named)
	{
		const int32 Is = Areas.IndexOfByPredicate([&One](const UClass* Class) { return Purr::CodeName(*Class) == One.Area; });
		if (Is == INDEX_NONE && All.Num() && IsIn(One.Class))
		{
			Errors.Add(FPurrSaid::Of(One.At, TEXT("PUE0089"), FString::Printf(TEXT("none of the match's baked ground is %s, so its mask has nothing in it. Put a Nav Modifier Volume with that Area Class where it belongs, choose Build > Build Paths and save the level"), *One.Area), false));
		}
		bool bHad = false;
		Written.Add(One.Area, &bHad);
		if (!bHad)
		{
			Out += FString::Printf(TEXT("const int UnrealNavArea_%s = %d;\n"), *One.Area, Is == INDEX_NONE ? 0 : int32(1u << Is));
		}
	}
	TArray<FString> Costs, Entering;
	bool bCosts = false, bEntering = false;
	for (const UClass* One : Areas)
	{
		UNavArea* Area = One->GetDefaultObject<UNavArea>();
		const double Cost = Area->DefaultCost, Enters = Area->GetFixedAreaEnteringCost();
		Costs.Add(Number(FMath::Max(Cost, 0.001))); // One that costs nothing is far cheaper than any other
		Entering.Add(Number(FMath::Max(Enters, 0.0) / 100)); // By the centimeter in Unreal, and by the meter here
		bCosts |= Cost != 1;
		bEntering |= Enters > 0;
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
		Row += bCosts ? TEXT(", \"costs\": [") + FString::Join(Costs, TEXT(", ")) + TEXT("]") : FString();
		Row += bEntering ? TEXT(", \"entering\": [") + FString::Join(Entering, TEXT(", ")) + TEXT("]") : FString();
		Row += FString(TEXT(",\n\"vertices\": [")) + Points.ToView() + TEXT("],\n\"indices\": [") + Corners.ToView() + TEXT("]");
		Row += Areas.Num() > 1 ? FString(TEXT(",\n\"areas\": [")) + Its.ToView() + TEXT("] }") : FString(TEXT(" }"));
		Rows.Add(MoveTemp(Row));
	}
	FString Map; // Where each is asked, as a line more above it makes nothing again
	for (const FAsk& Ask : Asks)
	{
		FString Path, Line;
		if (!IsIn(Ask.Class))
		{
			continue;
		}
		if (Ask.At.Split(TEXT(":"), &Path, &Line, ESearchCase::CaseSensitive, ESearchDir::FromEnd))
		{
			Asked.Add(FString::Printf(TEXT("{ \"agent\": %s, \"said\": %s, \"at\": %d%s }"), *Quoted(Ask.Agent), *Quoted(Ask.Said), Asked.Num() + 1,
				Ask.bWalks ? TEXT(", \"walks\": true") : Ask.Class == TEXT("*") ? TEXT(", \"anyone\": true") : TEXT("")));
			Map += FString::Printf(TEXT("%d\t%s\t%s\t1\n"), Asked.Num(), *Path, *Line);
		}
	}
	const FString Whole = TEXT("{ \"purrbake\": 1, \"host\": \"unreal\", \"navmeshes\": {\n\"meshes\": [\n") + FString::Join(Rows, TEXT(",\n")) + TEXT("\n],\n\"asks\": [\n") + FString::Join(Asked, TEXT(",\n")) + TEXT("\n]") + (Grounds.ContainsByPredicate([this](const FString& One) { return IsIn(One); }) ? TEXT(", \"ground\": true") : TEXT("")) + TEXT(" } }\n");
	Files.Add(TEXT("navmeshes.purrbake"), Utf8(Whole));
	Files.Add(TEXT("navmeshes.purrbake.map"), Utf8(Map));
	return Out;
}
