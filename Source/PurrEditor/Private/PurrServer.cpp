#include "PurrServer.h"

#include "Async/Async.h"
#include "HAL/FileManager.h"
#include "IUATHelperModule.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/EngineVersionComparison.h"
#include "Misc/FileHelper.h"
#include "Misc/MonitoredProcess.h"
#include "Misc/Paths.h"
#include "PurrBuild.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrPackage.h"
#include "PurrSettings.h"
#include "PurrToolchain.h"
#include "Settings/PlatformsMenuSettings.h"
#include "Settings/ProjectPackagingSettings.h"
#include "Styling/AppStyle.h"
#include "UnrealEdMisc.h"

#define LOCTEXT_NAMESPACE "Purr"

namespace
{
	// What each is run with: it draws and plays nothing, asks nobody, and has a log of its own beside the editor's
	const TCHAR* const Quiet = TEXT("-run=PurrAuthenticator\n-nullrhi\n-nosound\n-nosplash\n-unattended\n-silent\n-notraceserver\n-log=PurrAuthenticator.log\n");

	FString Named()
	{
		return GetDefault<UPurrSettings>()->Authenticator.GetAssetName();
	}

	bool Write(const FString& Program, const FString& Lines)
	{
		const FString File = Program + TEXT(".authenticator");
		if (FFileHelper::SaveStringToFile(Lines, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			return true;
		}
		UE_LOG(LogPurr, Error, TEXT("Can't write %s, by which the server finds %s. Check that the folder can be written, and build the server again."), *File, *Named());
		return false;
	}

	const TCHAR* const Here = PLATFORM_LINUX ? TEXT("Linux") : PLATFORM_MAC ? TEXT("Mac") : TEXT("Win64");

	// What the cooker calls a system, and UAT the folder it stages it in
	const TCHAR* Cooked(const TCHAR* System)
	{
		return FCString::Strcmp(System, TEXT("Win64")) ? System : TEXT("Windows");
	}

	// The game's own program in a staging directory: <Windows>/<Project>/Binaries/<system>/, or in its .app
	FString GameIn(const FString& Directory, const TCHAR* System)
	{
		const FString Staged = Directory / Cooked(System);
		const FString Project = FApp::GetProjectName();
		TArray<FString> Found;
		if (FCString::Strcmp(System, TEXT("Mac")) == 0)
		{
			IFileManager::Get().FindFilesRecursive(Found, *Staged, *(Project + TEXT("*")), true, false);
			Found.RemoveAll([](const FString& File) { return !File.Contains(TEXT(".app/Contents/MacOS/")); });
			return Found.Num() ? Found[0] : FString();
		}
		const FString Folder = Staged / Project / TEXT("Binaries") / System;
		IFileManager::Get().FindFiles(Found, *(Folder / Project + TEXT("*")), true, false);
		Found.RemoveAll([](const FString& File)
		{
			const FString End = FPaths::GetExtension(File);
			return !End.IsEmpty() && End != TEXT("exe"); // Linux' has none, and its symbols do
		});
		return Found.Num() ? Folder / Found[0] : FString();
	}

	// Has purr start what was packaged as the server will, and warns where it doesn't: it may need what the server's own
	// machine has alone
	void Try(const FString& Purr, const FString& Program, const FString& Authenticator)
	{
		int32 Code = -1;
		FString Out, Said;
		if (FPlatformProcess::ExecProcess(*Purr, *FString::Printf(TEXT("server-check \"%s\""), *Program), &Code, &Out, &Said) && Code == 0)
		{
			return;
		}
		UE_LOG(LogPurr, Warning, TEXT("%s doesn't start here, beside the dedicated server:\n%s"), *Authenticator,
			*(Out + Said).Replace(TEXT("purr: error: "), TEXT("")).TrimEnd());
	}

	bool Packaged(const FString& Program, const TCHAR* System, bool bDone)
	{
		const FString Folder = Program + TEXT(".auth"), Game = bDone ? GameIn(Folder, System) : FString();
		if (Game.IsEmpty())
		{
			UE_LOG(LogPurr, Error, TEXT("The project didn't package, so %s doesn't run beside the dedicated server, and nobody can join it. Fix what's above, and build the server again. Or start it with --authenticator \"<command>\", a program of yours that checks who joins, or with --anonymous to let anyone in."), *Named());
			return false;
		}
		// The matches of an earlier package of the game, which are staged with any: it plays none
		TArray<FString> Matches;
		IFileManager::Get().FindFilesRecursive(Matches, *Folder, *FPaths::GetCleanFilename(UPurrMatch::StagedFolder()), false, true);
		for (const FString& One : Matches)
		{
			IFileManager::Get().DeleteDirectory(*One, false, true);
		}
		if (!Write(Program, FString::Printf(TEXT("./%s\n%s"), *Game.Mid(FPaths::GetPath(Program).Len() + 1), Quiet)))
		{
			return false;
		}
		if (FCString::Strcmp(System, Here)) // Another system's runs there alone
		{
			return true;
		}
		const FString Purr = FPurrToolchain::FindPurr();
		if (IsRunningCommandlet())
		{
			Try(Purr, Program, Named());
			return true;
		}
		Async(EAsyncExecution::Thread, [Purr, Program, Authenticator = Named()] { Try(Purr, Program, Authenticator); });
		return true;
	}

	// The project packaged with no level but one of Unreal's empty ones: what's left is its code, and what its settings name
	FString Packs(const FString& Program, const TCHAR* System)
	{
		const UPlatformsMenuSettings* Menu = GetDefault<UPlatformsMenuSettings>(); // What Platforms > Package Project packages, so its code is compiled once
		const UProjectPackagingSettings* Project = GetDefault<UProjectPackagingSettings>();
#if UE_VERSION_OLDER_THAN(5, 7, 0)
		// It has them for each platform there
		EProjectPackagingBuildConfigurations As = Menu->GetBuildConfigurationForPlatform(Cooked(System));
		const FString Picked = Menu->GetBuildTargetForPlatform(Cooked(System));
#else
		EProjectPackagingBuildConfigurations As = Menu->GetPackageBuildConfiguration();
		const FString Picked = Menu->PackageBuildTarget;
#endif
		if (As == EProjectPackagingBuildConfigurations::PPBC_MAX)
		{
			As = Project->BuildConfiguration;
		}
		const FString Target = Picked.IsEmpty() ? Project->BuildTarget : Picked;
		FString Cooks = FString(TEXT("-NoDefaultMaps -NoGameAlwaysCook ")) + FPurrPackage::NoMatches, Cache;
		if (FParse::Value(FCommandLine::Get(), TEXT("-DDC="), Cache)) // How this editor was told to keep what it makes
		{
			Cooks += TEXT(" -DDC=") + Cache;
		}
		if (FParse::Param(FCommandLine::Get(), TEXT("NoZenAutoLaunch")))
		{
			Cooks += TEXT(" -NoZenAutoLaunch");
		}
		return FString::Printf(TEXT("BuildCookRun -project=\"%s\" -platform=%s -clientconfig=%s%s -build -cook -stage -pak -stagingdirectory=\"%s\" -CookOutputDir=\"%s\" -MapsToCook=/Engine/Maps/Entry ")
			TEXT("-AdditionalCookerOptions=\"%s\" -nocompileeditor -skipbuildeditor -nodebuginfo -nop4 -utf8output -unattended"),
			*FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()), System, LexToString(UProjectPackagingSettings::ConfigurationInfo[int32(As)].Configuration),
			Target.IsEmpty() ? TEXT("") : *(TEXT(" -target=") + Target), *(Program + TEXT(".auth")),
			*FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("PurrServer/Cooked") / Cooked(System)), *Cooks); // Where UAT looks for it
	}
}

bool FPurrServerAuth::Place(const FString& Program, bool bPackaged, bool bLinux)
{
	if (GetDefault<UPurrSettings>()->Authenticator.IsNull())
	{
		return true;
	}
	if (!bPackaged && !bLinux)
	{
		// The build of this editor, which starts no cache server for the little it loads. Unreal 5.9 has no cache without one
		const TCHAR* const Graph = FApp::IsEngineInstalled() ? TEXT("InstalledNoZenLocalFallback") : TEXT("NoZenLocalFallback");
		FString Stores;
		const bool bNoZen = GConfig->GetString(TEXT("DerivedDataCacheGraphs"), Graph, Stores, GEngineIni);
		return Write(Program, FString::Printf(TEXT("%s\n%s\n%s-NoShaderCompile\n%s"), *FUnrealEdMisc::Get().GetExecutableForCommandlets(),
			*FPaths::ConvertRelativePathToFull(FPaths::GetProjectFilePath()), Quiet, bNoZen ? *FString::Printf(TEXT("-NoZenAutoLaunch\n-DDC=%s\n"), Graph) : TEXT("")));
	}
	const TCHAR* const System = bLinux ? TEXT("Linux") : Here;
	FString Help;
	const ITargetPlatform* Platform = GetTargetPlatformManagerRef().FindTargetPlatform(bLinux ? TEXT("Linux") : TEXT("Windows"));
	if (bLinux && !PLATFORM_LINUX && !(Platform && Platform->IsSdkInstalled(true, Help)))
	{
		UE_LOG(LogPurr, Warning, TEXT("This Unreal can't package a project for Linux, so %s isn't beside the dedicated server, and nobody can join it. Add Linux to this Unreal in the Epic Games Launcher (Options) and install the cross-compile toolchain Epic's page \"Linux Development Requirements\" names for it, or build the server on Linux. Or start it with --authenticator \"<command>\", a program of yours that checks who joins, or with --anonymous to let anyone in."), *Named());
		return true;
	}
	const FString Words = Packs(Program, System);
	if (IsRunningCommandlet())
	{
		FSerializedUATProcess Run(Words);
		TAtomic<bool> bOver = false;
		int32 Code = 1;
		Run.OnOutput().BindLambda([](const FString& Line) { UE_LOG(LogPurr, Display, TEXT("%s"), *Line); });
		Run.OnCompleted().BindLambda([&](int32 Its) { Code = Its; bOver = true; });
		Run.OnCanceled().BindLambda([&] { bOver = true; });
		Run.OnLaunchFailed().BindLambda([&] { bOver = true; });
		Run.Launch();
		while (!bOver)
		{
			FPlatformProcess::Sleep(0.05f);
		}
		return Packaged(Program, System, Code == 0);
	}
	IUATHelperModule::Get().CreateUatTask(Words, FText::FromString(FPaths::GetCleanFilename(Program)), FText::Format(LOCTEXT("Authenticator", "Packaging {0}"), FText::FromString(Named())),
		LOCTEXT("AuthenticatorShort", "Authenticator"), FAppStyle::GetBrush(TEXT("MainFrame.PackageProject")), nullptr, [Program, System](FString Ended, double)
		{
			AsyncTask(ENamedThreads::GameThread, [Program, System, Ended] { Packaged(Program, System, Ended == TEXT("Completed")); });
		}, FPaths::GetPath(Program));
	return true;
}

#undef LOCTEXT_NAMESPACE
