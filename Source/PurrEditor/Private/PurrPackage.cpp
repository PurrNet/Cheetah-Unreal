#include "PurrPackage.h"

#include "AssetRegistry/AssetRegistryState.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Interfaces/ITargetPlatform.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PurrBuild.h"
#include "PurrConsensus.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrSettings.h"
#include "UObject/ICookInfo.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	FDelegateHandle Finished;

	// The levels that went into the game, from the registry the cook has just written
	TArray<FString> LevelsOf(const UE::Cook::ICookInfo& Cook, const ITargetPlatform* Platform)
	{
		TArray<FString> Levels;
		FAssetRegistryState Cooked;
		const FString File = Cook.GetCookMetadataOutputFolder(Platform) / GetDevelopmentAssetRegistryFilename();
		if (!FAssetRegistryState::LoadFromDisk(*File, FAssetRegistryLoadOptions(), Cooked))
		{
			UE_LOG(LogPurr, Error, TEXT("Can't read %s, which says what levels the game has, so none of their matches were built. Package the game again."), *File);
			return Levels;
		}
		Cooked.EnumerateAllAssets([&](const FAssetData& Asset)
		{
			const FAssetPackageData* Data = Cooked.GetAssetPackageData(Asset.PackageName);
			const FString Name = Asset.PackageName.ToString();
			if (Asset.AssetClassPath == UWorld::StaticClass()->GetClassPathName() && Data && Data->DiskSize >= 0 && !Name.StartsWith(TEXT("/Engine/")))
			{
				Levels.AddUnique(Name);
			}
		});
		Levels.Sort();
		return Levels;
	}

	// The newest of a name that purr numbers: game-3.dll
	FString Newest(const FString& Folder, const TCHAR* Start, const FString& End)
	{
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *(Folder / FString(Start) + TEXT("*") + End), true, false);
		FString Best;
		int32 Most = 0;
		for (const FString& Name : Names)
		{
			const FString Number = Name.Mid(FCString::Strlen(Start)).LeftChop(End.Len());
			if (Number.IsNumeric() && FCString::Atoi(*Number) > Most)
			{
				Most = FCString::Atoi(*Number);
				Best = Name;
			}
		}
		return Best;
	}

	bool Stage(const FString& Built, const FString& To, const FString& End)
	{
		TArray<FString> Names;
		IFileManager& Files = IFileManager::Get();
		Files.FindFiles(Names, *(Built / TEXT("*") + End), true, false); // Its own, and any a package's C brought
		Names.RemoveAll([](const FString& Name) { return Name.StartsWith(TEXT("game-")); });
		Names.Append({ Newest(Built, TEXT("game-"), End), TEXT("game.fields") });
		const FString Pack = Newest(Built, TEXT("pack-"), FString());
		if (!Pack.IsEmpty())
		{
			Names.Add(Pack);
		}
		for (const FString& Name : Names)
		{
			if (Name.IsEmpty() || Files.Copy(*(To / Name), *(Built / Name)) != COPY_OK)
			{
				UE_LOG(LogPurr, Error, TEXT("Can't copy %s into %s. Check that the disk has room, and package the game again."), *(Built / Name), *To);
				return false;
			}
		}
		return FFileHelper::SaveStringToFile(TEXT("Loaded where it is, as no build replaces it.\n"), *(To / TEXT("exported")));
	}

	// The packaged game's Consensus rooms take its match once the project has it. A warning, not a failed package: the game
	// may open no room at all
	void Register(const FString& Name, const FString& Built, const FString& System)
	{
		const UPurrSettings* Settings = GetDefault<UPurrSettings>();
		const FString Project = Settings->ProjectKey.TrimStartAndEnd();
		if (Settings->HostingMode != EPurrHostingMode::Consensus)
		{
			return;
		}
		if (Project.IsEmpty())
		{
			UE_LOG(LogPurr, Warning, TEXT("The match of %s has no PurrNet project, so Open and Join will be refused in this packaged game: rooms without one work in the editor only. Set Project Settings > Plugins > PurrNet Cheetah > Project Key to a free project's public key from purrnet.dev and package again. If the game doesn't use Consensus, set Hosting Mode there to Player Hosted."), *Name);
			return;
		}
		const FString Why = FPurrConsensus::RegisterPackaged(Project, Built, System);
		if (!Why.IsEmpty())
		{
			UE_LOG(LogPurr, Warning, TEXT("The match of %s isn't registered for Consensus, so Open will be refused in this packaged game. %s If the game doesn't use Consensus, set Project Settings > Plugins > PurrNet Cheetah > Hosting Mode to Player Hosted."), *Name, *Why);
		}
	}

	void Package(const FString& Name, const FString& System, const FString& How, const FString& End)
	{
		UPackage* Package = LoadPackage(nullptr, *Name, LOAD_None);
		TStrongObjectPtr<UWorld> World(Package ? UWorld::FindWorldInPackage(Package) : nullptr);
		if (!World)
		{
			return; // The cook has said why
		}
		const bool bMade = !World->bIsWorldInitialized;
		if (bMade)
		{
			World->WorldType = EWorldType::Editor;
			World->InitWorld(UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).RequiresHitProxies(false)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false));
			World->UpdateWorldComponents(true, false);
		}
		if (FPurrBuild::IsWanted(World.Get()))
		{
			const FString Key = UPurrMatch::StagedName(Name), Work = FPaths::ProjectIntermediateDir() / TEXT("PurrPackage") / System / Key;
			if (FPurrBuild::Build(World.Get(), Work / TEXT("Source"), Work / TEXT("Blueprints"), Work / TEXT("Built"), How))
			{
				if (Stage(Work / TEXT("Built"), UPurrMatch::StagedFolder() / Key, End))
				{
					Register(Name, Work / TEXT("Built"), System);
				}
			}
			else
			{
				UE_LOG(LogPurr, Error, TEXT("The match of %s didn't build, so the game isn't whole. Fix what's above, and package it again."), *Name);
			}
		}
		if (bMade)
		{
			World->CleanupWorld();
		}
	}

	void Cooked(UE::Cook::ICookInfo& Cook)
	{
		if (Cook.GetCookType() != UE::Cook::ECookType::ByTheBook || Cook.GetProcessType() == UE::Cook::EProcessType::Worker)
		{
			return;
		}
		// Always there, as the plugin's Config/Game.ini has it staged
		IFileManager::Get().DeleteDirectory(*UPurrMatch::StagedFolder(), false, true);
		IFileManager::Get().MakeDirectory(*UPurrMatch::StagedFolder(), true);
		const TArray<const ITargetPlatform*> Platforms = Cook.GetSessionPlatforms();
		if (Platforms.Num() > 1)
		{
			UE_LOG(LogPurr, Error, TEXT("The match is packaged for one platform at a time, and this cook has %d. Package each on its own."), Platforms.Num());
			return;
		}
		for (const ITargetPlatform* Platform : Platforms)
		{
			const FString System = Platform->IniPlatformName(), Here = FPlatformProperties::IniPlatformName();
			const bool bLinux = System == TEXT("Linux");
			for (const FString& Level : LevelsOf(Cook, Platform))
			{
				if (System != Here && !bLinux)
				{
					UE_LOG(LogPurr, Error, TEXT("The match of %s can't be built for %s here. Package for it on %s, or for Windows or Linux."), *Level, *System, *System);
					return;
				}
				Package(Level, System, FString(TEXT(" --release")) + (bLinux && System != Here ? TEXT(" --linux") : TEXT("")),
					System == TEXT("Windows") ? TEXT(".dll") : System == TEXT("Mac") ? TEXT(".dylib") : TEXT(".so"));
			}
		}
	}
}

void FPurrPackage::Begin()
{
	Finished = UE::Cook::FDelegates::CookFinished.AddStatic(&Cooked);
}

void FPurrPackage::End()
{
	UE::Cook::FDelegates::CookFinished.Remove(Finished);
}
