#include "PurrWatch.h"

#include "DirectoryWatcherModule.h"
#include "IDirectoryWatcher.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

void FPurrWatch::Follow(const TArray<FPurrRead>& Reads)
{
	if (Read == Reads)
	{
		return;
	}
	End();
	Read = Reads;
	IDirectoryWatcher* Watcher = FModuleManager::LoadModuleChecked<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")).Get();
	const FString Own = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir());
	for (const FPurrRead& One : Reads)
	{
		const bool bFile = One.Ends.IsEmpty();
		const FString Folder = bFile ? FPaths::GetPath(One.Path) : One.Path;
		if (!Watcher || !FPaths::DirectoryExists(Folder) || FPaths::IsUnderDirectory(Folder, Own)) // The editor writes what's there for each build
		{
			continue;
		}
		FFolder& Its = Folders.AddDefaulted_GetRef();
		Its.Path = Folder;
		Watcher->RegisterDirectoryChangedCallback_Handle(Folder, IDirectoryWatcher::FDirectoryChanged::CreateLambda([this, One, bFile](const TArray<FFileChangeData>& Files)
		{
			const bool bAny = Files.ContainsByPredicate([&](const FFileChangeData& File)
			{
				if (bFile)
				{
					return FPaths::GetCleanFilename(File.Filename) == FPaths::GetCleanFilename(One.Path);
				}
				// purr writes those headers itself, beside what they're of
				return !File.Filename.EndsWith(TEXT(".purr.h")) && One.Ends.ContainsByPredicate([&File](const FString& End) { return End.IsEmpty() || File.Filename.EndsWith(End); });
			});
			if (bAny && OnChanged)
			{
				OnChanged();
			}
		}), Its.Handle, bFile ? uint32(IDirectoryWatcher::IgnoreChangesInSubtree) : 0);
	}
}

void FPurrWatch::End()
{
	if (FDirectoryWatcherModule* Module = FModuleManager::GetModulePtr<FDirectoryWatcherModule>(TEXT("DirectoryWatcher")); Module && Module->Get())
	{
		for (const FFolder& One : Folders)
		{
			Module->Get()->UnregisterDirectoryChangedCallback_Handle(One.Path, One.Handle);
		}
	}
	Folders.Reset();
	Read.Reset();
}
