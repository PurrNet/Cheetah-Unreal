#include "PurrWhole.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "LevelInstance/LevelInstanceSubsystem.h"
#include "LevelInstance/LevelInstanceTypes.h"
#include "PurrBodies.h"
#include "Simulated.h"
#include "UObject/PackageReload.h"
#include "WorldPartition/DataLayer/DataLayerInstance.h"
#include "WorldPartition/DataLayer/DataLayerManager.h"
#include "WorldPartition/HLOD/HLODActor.h"
#include "WorldPartition/NavigationData/NavigationDataChunkActor.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionHelpers.h"

namespace
{
	// Listens from the first time it's asked, before which nothing is kept
	struct FChanges
	{
		TSet<FName> Packages; // With the level's own for one of its Actors'

		void Add(const FString& Package)
		{
			Packages.Add(*Package);
			// /Game/__ExternalActors__/Maps/Arena/0/AB/0123 is an Actor of /Game/Maps/Arena
			for (const TCHAR* Folder : { TEXT("/__ExternalActors__/"), TEXT("/__ExternalObjects__/") })
			{
				const int32 At = Package.Find(Folder, ESearchCase::CaseSensitive);
				if (At != INDEX_NONE)
				{
					FString Level = Package.Left(At) + Package.Mid(At + FCString::Strlen(Folder) - 1);
					for (int32 i = 0, Slash; i < 3 && Level.FindLastChar(TEXT('/'), Slash); i++)
					{
						Level.LeftInline(Slash);
					}
					Packages.Add(*Level);
				}
			}
		}

		FChanges()
		{
			UPackage::PackageMarkedDirtyEvent.AddLambda([this](UPackage* Package, bool)
			{
				Add(Package->GetName());
			});
			FCoreUObjectDelegates::OnPackageReloaded.AddLambda([this](EPackageReloadPhase, FPackageReloadedEvent* Event)
			{
				if (const UPackage* Package = Event ? Event->GetNewPackage() : nullptr)
				{
					Add(Package->GetName());
				}
			});
			if (IAssetRegistry* Assets = IAssetRegistry::Get())
			{
				auto Take = [this](TConstArrayView<FAssetData> All)
				{
					for (const FAssetData& One : All)
					{
						Add(One.PackageName.ToString());
					}
				};
				Assets->OnAssetsUpdatedOnDisk().AddLambda(Take);
				Assets->OnAssetsAdded().AddLambda(Take);
				Assets->OnAssetsRemoved().AddLambda(Take);
			}
		}
	};

	FChanges& Changed()
	{
		static FChanges Is;
		return Is;
	}

	// The packages of the Level Instances that hold no simulated Actor, and the levels that says it of
	TMap<FName, TSet<FName>>& Plain()
	{
		static TMap<FName, TSet<FName>> Is;
		return Is;
	}

	// What was read of a package that has changed since is read again
	void Settle()
	{
		const TSet<FName> Now = MoveTemp(Changed().Packages);
		Changed().Packages.Reset();
		if (Now.Num())
		{
			for (auto It = Plain().CreateIterator(); It; ++It)
			{
				if (Now.Contains(It->Key) || Now.Intersect(It->Value).Num())
				{
					It.RemoveCurrent();
				}
			}
		}
		FPurrBodies::Forget(Now);
	}

	bool LayersBegin(const TArray<const UDataLayerInstance*>& Layers, const UWorldPartition* Partition)
	{
		bool bAny = false, bAll = true, bHas = false;
		for (const UDataLayerInstance* One : Layers)
		{
			if (!One || !One->IsRuntime())
			{
				continue;
			}
			bool bBegins = true;
			for (const UDataLayerInstance* Up = One; Up; Up = Up->GetParent())
			{
				bBegins &= !Up->IsRuntime() || Up->GetInitialRuntimeState() == EDataLayerRuntimeState::Activated;
			}
			bHas = true;
			bAny |= bBegins;
			bAll &= bBegins;
		}
		return !bHas || (Partition && Partition->GetDataLayersLogicOperator() == EWorldPartitionDataLayersLogicOperator::And ? bAll : bAny);
	}

	bool IsInstance(const UClass* Class)
	{
		return Class && Class->ImplementsInterface(ULevelInstanceInterface::StaticClass());
	}
}

const AActor* FPurrWhole::InstanceOf(const AActor& Actor)
{
	const UWorld* World = Actor.GetWorld();
	const ULevelInstanceSubsystem* Instances = World ? World->GetSubsystem<ULevelInstanceSubsystem>() : nullptr;
	return Instances ? Cast<AActor>(Instances->GetOwningLevelInstance(Actor.GetLevel())) : nullptr;
}

FName FPurrWhole::LevelOf(const AActor& Instance)
{
	const ILevelInstanceInterface* Its = Cast<ILevelInstanceInterface>(&Instance);
	return Its ? FName(*Its->GetWorldAssetPackage()) : NAME_None;
}

bool FPurrWhole::Begins(const AActor& Actor)
{
	const UWorld* World = Actor.GetWorld();
	const UWorldPartition* Partition = World ? World->GetWorldPartition() : nullptr;
	return !Partition || LayersBegin(Actor.GetDataLayerInstances(), Partition); // With those of the Level Instances it's in
}

FName FPurrWhole::LoadedFor(const AActor& Actor) const
{
	FName Whose;
	for (const AActor* One = Packages.Num() ? &Actor : nullptr; One; One = InstanceOf(*One))
	{
		const UPackage* Its = One->GetExternalPackage();
		Whose = Its && Packages.Contains(Its->GetFName()) ? Its->GetFName() : Whose;
	}
	return Whose;
}

FPurrWhole::FPurrWhole(UWorld* Level, bool bScenery, bool bGround)
{
	if (!Level || Level->IsGameWorld())
	{
		return;
	}
	// The level itself, also while Play runs, where a package loaded is a copy that plays
	const FTemporaryPlayInEditorIDOverride AsEdited(INDEX_NONE);
	const TGuardValue<bool> NotPlaying(GIsPlayInEditorWorld, false);
	Settle();
	UWorldPartition* Partition = Level->GetWorldPartition();
	if (Partition && Partition->IsInitialized())
	{
		const UDataLayerManager* Layers = Partition->GetDataLayerManager();
		TSet<FName> Skipped;
		TSet<FGuid> Wanted;
		TFunction<void(const FGuid&)> Want = [&](const FGuid& Which)
		{
			const FWorldPartitionActorDescInstance* One = Partition->GetActorDescInstance(Which);
			if (!One || One->IsLoaded() || Wanted.Contains(Which))
			{
				return;
			}
			Wanted.Add(Which);
			// What it names is loaded with it, and registered only so
			for (const FGuid& Named : One->GetReferences())
			{
				Want(Named);
			}
		};
		FWorldPartitionHelpers::ForEachActorDescInstance(Partition, [&](const FWorldPartitionActorDescInstance* One)
		{
			const UClass* Class = One->GetActorNativeClass();
			if (One->IsLoaded() || One->GetActorIsEditorOnly() || !Class || Class->IsChildOf(AWorldPartitionHLOD::StaticClass()))
			{
				return true;
			}
			const FName Package = One->GetActorPackage();
			const bool bInstance = IsInstance(Class);
			if (Class->IsChildOf(ASimulatedActor::StaticClass()) || (bGround && Class->IsChildOf(ANavigationDataChunkActor::StaticClass())) || (!bScenery && bInstance && !Plain().Contains(Package)))
			{
				Want(One->GetGuid());
				return true;
			}
			TArray<const UDataLayerInstance*> On;
			for (const FName Layer : One->GetDataLayerInstanceNames().ToArray())
			{
				On.Add(Layers ? Layers->GetDataLayerInstanceFromName(Layer) : nullptr);
			}
			if (!bScenery || !LayersBegin(On, Partition))
			{
				return true;
			}
			if (FPurrBodies::Knows(Package))
			{
				Skipped.Add(Package);
			}
			else
			{
				Want(One->GetGuid());
			}
			return true;
		});
		{
			const FWorldPartitionLoadingContext::FDeferred Together;
			for (const FGuid& Which : Wanted)
			{
				const FWorldPartitionActorDescInstance* One = Partition->GetActorDescInstance(Which);
				Packages.Add(One->GetActorPackage());
				Skipped.Remove(One->GetActorPackage());
				Loaded.Emplace(One->GetContainerInstance(), Which);
			}
		}
		Left = Skipped.Array();
	}
	// What a Level Instance holds, those in it too. Its own editor loads one in a frame of its own, which may be yet to come
	TSet<const AActor*> Asked;
	for (bool bMore = true; bMore;)
	{
		bMore = false;
		TArray<ILevelInstanceInterface*> Its;
		for (TActorIterator<AActor> Actor(Level); Actor; ++Actor)
		{
			ILevelInstanceInterface* One = IsInstance(Actor->GetClass()) ? Cast<ILevelInstanceInterface>(*Actor) : nullptr;
			if (One && !Asked.Contains(*Actor) && !Actor->IsEditorOnly() && One->HasValidLevelInstanceID() && One->IsLoadingEnabled() && One->IsWorldAssetValid() && !One->IsLoaded() && !One->IsEditing())
			{
				Asked.Add(*Actor);
				Its.Add(One);
			}
		}
		for (ILevelInstanceInterface* One : Its)
		{
			if (!One->IsLoaded())
			{
				One->GetLevelInstanceSubsystem()->BlockLoadLevelInstance(One);
				bMore = true;
			}
		}
	}
	if (Packages.Num())
	{
		TMap<FName, TSet<FName>> Holds;
		for (TActorIterator<AActor> Actor(Level); Actor; ++Actor)
		{
			const FName Whose = IsInstance(Actor->GetClass()) ? LoadedFor(**Actor) : NAME_None;
			if (!Whose.IsNone())
			{
				Holds.FindOrAdd(Whose).Add(LevelOf(**Actor));
			}
		}
		for (TActorIterator<ASimulatedActor> Actor(Level); Actor; ++Actor)
		{
			Holds.Remove(LoadedFor(**Actor));
		}
		Plain().Append(MoveTemp(Holds));
	}
	Changed().Packages.Reset(); // Loading it was no change
}

FPurrWhole::~FPurrWhole()
{
	const FTemporaryPlayInEditorIDOverride AsEdited(INDEX_NONE);
	const TGuardValue<bool> NotPlaying(GIsPlayInEditorWorld, false);
	const FWorldPartitionLoadingContext::FDeferred Together;
	Loaded.Empty();
}
