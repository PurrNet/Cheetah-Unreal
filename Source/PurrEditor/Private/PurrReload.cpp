#include "PurrReload.h"

#include "DirectoryWatcherModule.h"
#include "Editor.h"
#include "IDirectoryWatcher.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PurrBuild.h"
#include "PurrBuildRun.h"
#include "PurrMatch.h"
#include "PurrToolchain.h"

FPurrReload::FPurrReload() = default;
FPurrReload::~FPurrReload() = default;

void FPurrReload::Begin(const FString& Level)
{
	End();
	Built = Level;
	const auto Touch = [this] { Changed = FPlatformTime::Seconds(); };
	Compiled = GEditor->OnBlueprintCompiled().AddLambda(Touch);
	// How far an action's value goes is by its keys (FPurrActionLimits), whose modifiers are in either
	Mapped = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([Touch](UObject* Of, FPropertyChangedEvent&)
	{
		for (; Of; Of = Of->GetOuter())
		{
			if (Of->IsA<UInputAction>() || Of->IsA<UInputMappingContext>())
			{
				Touch();
				return;
			}
		}
	});
	Watched = FPurrBuild::SourceFolder();
	if (IDirectoryWatcher* Watcher = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")).Get(); Watcher && FPaths::DirectoryExists(Watched))
	{
		Watcher->RegisterDirectoryChangedCallback_Handle(Watched, IDirectoryWatcher::FDirectoryChanged::CreateLambda([Touch](const TArray<FFileChangeData>& Files)
		{
			for (const FFileChangeData& File : Files)
			{
				const FString End = FPaths::GetExtension(File.Filename);
				if ((End == TEXT("h") && !File.Filename.EndsWith(TEXT(".purr.h"))) || End == TEXT("cpp") || End == TEXT("purr"))
				{
					Touch();
				}
			}
		}), Saved);
	}
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPurrReload::Follow), 0.05f);
}

void FPurrReload::End()
{
	FTSTicker::RemoveTicker(Ticker);
	Run.Reset();
	Reads.Reset();
	Built.Reset();
	bStale = false;
	Changed = 0;
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(Mapped);
	Mapped.Reset();
	if (Compiled.IsValid() && GEditor)
	{
		GEditor->OnBlueprintCompiled().Remove(Compiled);
	}
	if (FDirectoryWatcherModule* Module = FModuleManager::GetModulePtr<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")); Module && Saved.IsValid() && Module->Get())
	{
		Module->Get()->UnregisterDirectoryChangedCallback_Handle(Watched, Saved);
	}
	Saved.Reset();
	Compiled.Reset();
}

// The match looks for a newer library by itself, and what went wrong is in the Output Log
void FPurrReload::Done()
{
	bStale = !Run->IsBuilt();
	Run.Reset();
	Reads.Reset();
}

bool FPurrReload::IsCurrent(const FString& Level)
{
	while (Run && Run->Step())
	{
		FPlatformProcess::Sleep(0.01f);
	}
	if (Run)
	{
		Done();
	}
	return Built == Level && !bStale && Changed == 0;
}

bool FPurrReload::Follow(float)
{
	if (Run)
	{
		if (!Run->Step())
		{
			Done();
		}
		return true;
	}
	const FString Purr = FPurrToolchain::FindPurr();
	if (Changed == 0 || FPlatformTime::Seconds() - Changed < 0.15 || Purr.IsEmpty())
	{
		return true;
	}
	Changed = 0;
	Reads = MakeUnique<FPurrLevel>(Built);
	UWorld* Level = Reads->World();
	const FString Place = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir());
	Run = MakeUnique<FPurrBuildRun>();
	if (!Level || !Run->Start(Purr, Level, Place / TEXT("PurrSource"), Place / TEXT("PurrBlueprints"), FPaths::ConvertRelativePathToFull(FPaths::GetPath(UPurrMatch::LevelFile())), TEXT(" --dev")))
	{
		Done();
	}
	return true;
}
