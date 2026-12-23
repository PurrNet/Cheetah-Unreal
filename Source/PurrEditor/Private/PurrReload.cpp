#include "PurrReload.h"

#include "DataTableEditorUtils.h"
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
#include "PurrMessages.h"
#include "PurrToolchain.h"
#include "Simulated.h"
#include "UObject/UnrealType.h"

// Its editor changes a row in place and says it here, as an import of its file does
struct FPurrReload::FTables : FDataTableEditorUtils::INotifyOnDataTableChanged
{
	TFunction<void()> Touch;
	virtual void PreChange(const UDataTable*, FDataTableEditorUtils::EDataTableChangeInfo) override {}
	virtual void PostChange(const UDataTable*, FDataTableEditorUtils::EDataTableChangeInfo) override { Touch(); }
};

FPurrReload::FPurrReload() = default;
FPurrReload::~FPurrReload() = default;

void FPurrReload::Begin(const FString& Level)
{
	End();
	Built = Level;
	const auto Touch = [this] { Changed = FPlatformTime::Seconds(); };
	Compiled = GEditor->OnBlueprintCompiled().AddLambda(Touch);
	Edited = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([Touch](UObject* Of, FPropertyChangedEvent& Event)
	{
		// A slider let go of. How far an action's value goes is by its keys (FPurrActionLimits), whose modifiers are in either
		if (Event.ChangeType != EPropertyChangeType::Interactive && Of
			&& ((Purr::IsAsset(Of->GetClass()) && !Of->IsTemplate()) || Of->IsA<UInputAction>() || Of->IsA<UInputMappingContext>() || Of->GetTypedOuter<UInputAction>() || Of->GetTypedOuter<UInputMappingContext>()))
		{
			Touch();
		}
	});
	Tables = MakeUnique<FTables>();
	Tables->Touch = Touch;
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
	Tables.Reset();
	Built.Reset();
	bStale = false;
	Changed = 0;
	if (Compiled.IsValid() && GEditor)
	{
		GEditor->OnBlueprintCompiled().Remove(Compiled);
	}
	if (FDirectoryWatcherModule* Module = FModuleManager::GetModulePtr<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")); Module && Saved.IsValid() && Module->Get())
	{
		Module->Get()->UnregisterDirectoryChangedCallback_Handle(Watched, Saved);
	}
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(Edited);
	Saved.Reset();
	Compiled.Reset();
	Edited.Reset();
}

// The match looks for a newer library by itself
void FPurrReload::Done()
{
	bStale = !Run->IsBuilt();
	Run.Reset();
	Reads.Reset();
	if (bStale)
	{
		FPurrMessages::Notify(NSLOCTEXT("Purr", "NotReloaded", "The match plays on without your change, which has an error"));
	}
	else if (OnBuilt)
	{
		OnBuilt();
	}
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
	FPurrMessages::Clear();
	Reads = MakeUnique<FPurrLevel>(Built);
	UWorld* Level = Reads->World();
	const FString Place = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir());
	Run = MakeUnique<FPurrBuildRun>();
	if (!Level || !Run->Start(Purr, Level, Place / TEXT("PurrSource"), Place / TEXT("PurrBlueprints"), FPaths::ConvertRelativePathToFull(FPaths::GetPath(UPurrMatch::LevelFile())), FPurrBuild::PlayWords()))
	{
		Done();
	}
	return true;
}
