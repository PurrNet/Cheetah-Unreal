#include "PurrShared.h"

#include "Editor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PurrBuild.h"
#include "PurrBuildRun.h"
#include "PurrModule.h"
#include "PurrToolchain.h"

namespace
{
	FString ProjectFolder()
	{
		FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
		FPaths::NormalizeDirectoryName(Folder);
		return Folder;
	}

	const TCHAR* PackagesFile = TEXT("purr.packages");
}

FPurrShared::FPurrShared() = default;
FPurrShared::~FPurrShared() = default;

bool FPurrShared::HasPackages()
{
	return FPaths::FileExists(ProjectFolder() / PackagesFile);
}

void FPurrShared::Begin()
{
	End();
	Changed = FPlatformTime::Seconds(); // They may have been saved with no editor open
	Watch.OnChanged = [this] { Changed = FPlatformTime::Seconds(); };
	Watch.Follow({ { FPurrBuild::SourceFolder(), { TEXT(".purr") } }, { ProjectFolder() / PackagesFile, {} } }); // Until purr has said what it reads
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPurrShared::Follow), 0.1f);
}

void FPurrShared::End()
{
	FTSTicker::RemoveTicker(Ticker);
	Program.Reset();
	Changed = 0;
	Watch.End();
}

void FPurrShared::Done()
{
	Program->End(FPurrBlueprints());
	if (Program->Reads().Num())
	{
		Watch.Follow(Program->Reads());
	}
	Program.Reset();
}

void FPurrShared::Finish()
{
	while (Program && Program->Runs())
	{
		FPlatformProcess::Sleep(0.005f);
	}
	if (Program)
	{
		Done();
	}
}

bool FPurrShared::Follow(float)
{
	if (Program)
	{
		if (!Program->Runs())
		{
			Done();
		}
		return true;
	}
	// While it plays, the match is built again as they're saved, and that writes them (FPurrReload)
	if (Changed == 0 || FPlatformTime::Seconds() - Changed < 0.15 || GEditor->PlayWorld)
	{
		return true;
	}
	const FString Purr = FPurrToolchain::FindPurr();
	if (Purr.IsEmpty())
	{
		return true; // On its way
	}
	Changed = 0;
	WriteScript(Purr);
	Program = MakeUnique<FPurrProgram>();
	if (!Program->Start(Purr, FString::Printf(TEXT("unreal --shared \"%s\""), *ProjectFolder())))
	{
		Program.Reset();
	}
	return true;
}

// Intermediate/PurrShared, which the plugin's PreBuildSteps run (Purr.uplugin)
void FPurrShared::WriteScript(const FString& Purr)
{
	FString Named = FPaths::GetPath(Purr).IsEmpty() ? Purr : FPaths::ConvertRelativePathToFull(Purr);
#if PLATFORM_WINDOWS
	// A .bat is read in the system's code page, which a user's name may not be in: its folder is named by the variable
	FString Local = FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
	FPaths::NormalizeDirectoryName(Local);
	const bool bLocal = !Local.IsEmpty() && Named.RemoveFromStart(Local + TEXT("/"));
	Named = Named.Replace(TEXT("%"), TEXT("%%")).Replace(TEXT("/"), TEXT("\\"));
	Named = bLocal ? TEXT("%LOCALAPPDATA%\\") + Named : Named;
	const FString There = FPaths::GetPath(Purr).IsEmpty() ? FString() : FString::Printf(TEXT("if exist \"%s\" "), *Named);
	const FString Script = FString::Printf(TEXT("@echo off\r\n%s\"%s\" unreal --shared \"%%~dp0..\"\r\n"), *There, *Named);
	const TCHAR* Ending = TEXT(".bat");
#else
	Named = TEXT("'") + Named.Replace(TEXT("'"), TEXT("'\\''")) + TEXT("'");
	const FString There = FPaths::GetPath(Purr).IsEmpty() ? FString() : FString::Printf(TEXT("[ -x %s ] || exit 0\n"), *Named);
	const FString Script = FString::Printf(TEXT("%sexec %s unreal --shared \"$(dirname \"$0\")/..\"\n"), *There, *Named);
	const TCHAR* Ending = TEXT(".sh");
#endif
	const FString Place = ProjectFolder() / TEXT("Intermediate/PurrShared") + Ending;
	FString Had;
	if (!(FFileHelper::LoadFileToString(Had, *Place, FFileHelper::EHashOptions::None, FILEREAD_Silent) && Had == Script)
		&& !FFileHelper::SaveStringToFile(Script, *Place, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogPurr, Error, TEXT("Can't write %s, by which Unreal's build writes the headers of .purr files. Check that the disk has room and the file isn't read-only."), *Place);
	}
}
