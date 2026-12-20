#include "PurrReload.h"

#include "DirectoryWatcherModule.h"
#include "Editor.h"
#include "IDirectoryWatcher.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PurrBuild.h"
#include "PurrBuildRun.h"
#include "PurrMatch.h"
#include "PurrToolchain.h"

FPurrReload::FPurrReload() = default;
FPurrReload::~FPurrReload() = default;

void FPurrReload::Begin()
{
	End();
	const auto Touch = [this] { Changed = FPlatformTime::Seconds(); };
	Compiled = GEditor->OnBlueprintCompiled().AddLambda(Touch);
	Watched = FPurrBuild::SourceFolder();
	if (IDirectoryWatcher* Watcher = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")).Get(); Watcher && FPaths::DirectoryExists(Watched))
	{
		Watcher->RegisterDirectoryChangedCallback_Handle(Watched, IDirectoryWatcher::FDirectoryChanged::CreateLambda([Touch](const TArray<FFileChangeData>& Files)
		{
			for (const FFileChangeData& File : Files)
			{
				const FString End = FPaths::GetExtension(File.Filename);
				if (End == TEXT("h") || End == TEXT("cpp") || End == TEXT("purr"))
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
	Changed = 0;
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

bool FPurrReload::Follow(float)
{
	if (Run)
	{
		if (!Run->Step())
		{
			Run.Reset(); // The match looks for a newer library by itself, and what went wrong is in the Output Log
		}
		return true;
	}
	UWorld* Level = GEditor->GetEditorWorldContext().World();
	const FString Purr = FPurrToolchain::FindPurr();
	if (Changed == 0 || FPlatformTime::Seconds() - Changed < 0.15 || !Level || Purr.IsEmpty())
	{
		return true;
	}
	Changed = 0;
	const FString Place = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir());
	Run = MakeUnique<FPurrBuildRun>();
	if (!Run->Start(Purr, Level, Place / TEXT("PurrSource"), Place / TEXT("PurrBlueprints"), FPaths::ConvertRelativePathToFull(FPaths::GetPath(UPurrMatch::LevelFile())), TEXT(" --dev")))
	{
		Run.Reset();
	}
	return true;
}
