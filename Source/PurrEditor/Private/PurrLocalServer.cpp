#include "PurrLocalServer.h"

#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "PurrBuild.h"
#include "PurrBuildRun.h"
#include "PurrModule.h"
#include "PurrSettings.h"

namespace
{
	const TCHAR* const Goes = TEXT("running");    // The server ends once this file of its folder is gone
	const TCHAR* const MadeOf = TEXT("made.of");  // What it was built of
	const double EndsWithin = 1.0;                // Seconds it has to say goodbye to its players

	// What Play's match is now: its newest library, which each build that differs makes, and who checks its players
	FString Playing()
	{
		const FString Built = FPaths::GetPath(UPurrMatch::LevelFile());
		TArray<FString> Found;
		IFileManager::Get().FindFiles(Found, *(Built / TEXT("*game-*")), true, false);
		FString Newest;
		int32 Number = INDEX_NONE;
		for (const FString& File : Found)
		{
			const FString Base = FPaths::GetBaseFilename(File), End = FPaths::GetExtension(File);
			const FString Digits = Base.RightChop(Base.Find(TEXT("game-")) + 5);
			if ((End == TEXT("dll") || End == TEXT("so") || End == TEXT("dylib")) && Digits.IsNumeric() && FCString::Atoi(*Digits) > Number)
			{
				Number = FCString::Atoi(*Digits);
				Newest = Built / File;
			}
		}
		const FMD5Hash Hash = Newest.IsEmpty() ? FMD5Hash() : FMD5Hash::HashFile(*Newest);
		return Hash.IsValid() ? LexToString(Hash) + TEXT("\n") + GetDefault<UPurrSettings>()->Authenticator.ToString() : FString();
	}
}

FString FPurrLocalServer::Build(const FString& Level, const FString& Program)
{
	const FString Now = Playing(), Of = FPaths::GetPath(Program) / MadeOf;
	FString Was;
	if (!Now.IsEmpty() && IFileManager::Get().FileExists(*(Program + (PLATFORM_WINDOWS ? TEXT(".exe") : TEXT(""))))
		&& FFileHelper::LoadFileToString(Was, *Of, FFileHelper::EHashOptions::None, FILEREAD_Silent) && Was == Now)
	{
		return FString();
	}
	IFileManager::Get().Delete(*Of, false, true, true); // Until it's whole
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Program), true);
	const FPurrLevel Its(Level);
	if (!Its.World())
	{
		return FString::Printf(TEXT("the level %s can't be read. Save it in the editor, and press Play again."), *Level);
	}
	if (!FPurrBuild::BuildServer(Its.World(), Program, false))
	{
		return TEXT("it couldn't be built. See the errors above in the Output Log.");
	}
	FFileHelper::SaveStringToFile(Now, *Of, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	return FString();
}

FString FPurrLocalServer::Run(const FString& Level, int32 Port, bool bThisComputerAlone)
{
	Stop();
	Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("PurrServer/Play") / UPurrMatch::StagedName(Level));
	const FString Program = Folder / TEXT("server");
	const FString Why = Build(Level, Program);
	if (!Why.IsEmpty())
	{
		return Why;
	}
	if (!FFileHelper::SaveStringToFile(FString(), *(Folder / Goes)))
	{
		return FString::Printf(TEXT("%s can't be written. Check that the folder can be written, and press Play again."), *(Folder / Goes));
	}
	// By its name alone on Windows, in the server's own folder: a path with letters of another alphabet doesn't reach it there.
	// Whole elsewhere: on Linux, Unreal runs it in the editor's folder whatever it's given
	const FString While = PLATFORM_WINDOWS ? FString(Goes) : TEXT("\"") + Folder / Goes + TEXT("\"");
	const FString Words = FString::Printf(TEXT("--one-match --udp-only --while %s --parent %u --port %d%s%s"), *While, FPlatformProcess::GetCurrentProcessId(), Port,
		bThisComputerAlone ? TEXT(" --local") : TEXT(""), GetDefault<UPurrSettings>()->Authenticator.IsNull() ? TEXT(" --anonymous") : TEXT(""));
	// A test's, which a server takes for a run with an end
	const TCHAR* const Hidden = TEXT("PURR_HIDDEN");
	const FString Was = FPlatformMisc::GetEnvironmentVariable(Hidden);
	if (!Was.IsEmpty())
	{
		FPlatformMisc::SetEnvironmentVar(Hidden, TEXT(""));
	}
	ON_SCOPE_EXIT
	{
		if (!Was.IsEmpty())
		{
			FPlatformMisc::SetEnvironmentVar(Hidden, *Was);
		}
	};
	FPlatformProcess::CreatePipe(Read, Write);
	Process = FPlatformProcess::CreateProc(*(Program + (PLATFORM_WINDOWS ? TEXT(".exe") : TEXT(""))), *Words, false, true, true, nullptr, 0, *Folder, Write);
	if (!Process.IsValid())
	{
		Forget();
		return FString::Printf(TEXT("%s can't be run. Check that no antivirus keeps it from running, and press Play again."), *Program);
	}
	return FString();
}

void FPurrLocalServer::Hear()
{
	TArray<uint8> Some;
	while (FPlatformProcess::ReadPipeToArray(Read, Some) && Some.Num())
	{
		Said.Append(Some);
	}
	for (int32 End = Said.Find('\n'); End != INDEX_NONE; End = Said.Find('\n'))
	{
		const FUTF8ToTCHAR Text(reinterpret_cast<const ANSICHAR*>(Said.GetData()), End);
		const FString Line = FString(FStringView(Text.Get(), Text.Length())).TrimEnd();
		Said.RemoveAt(0, End + 1);
		if (Line.StartsWith(TEXT("purr: dedicated server listening")))
		{
			bListens = true;
		}
		else if (!Line.IsEmpty())
		{
			Last.Add(Line);
			if (Last.Num() > 5)
			{
				Last.RemoveAt(0);
			}
			UE_LOG(LogPurr, Log, TEXT("Server: %s"), *Line);
		}
	}
}

IPurrLocalServer::EState FPurrLocalServer::Follow(FString& Why)
{
	if (!Process.IsValid())
	{
		return EState::None;
	}
	const bool bRuns = FPlatformProcess::IsProcRunning(Process); // Asked first, so its last words are read below
	Hear();
	if (bRuns)
	{
		return bListens ? EState::Listens : EState::Starts;
	}
	int32 Code = 0;
	const bool bEnded = FPlatformProcess::GetProcReturnCode(Process, &Code); // On Linux one that was killed or crashed has no code
	Why = Last.Num() ? FString::Join(Last, TEXT("\n")) : bEnded ? FString::Printf(TEXT("it exited with code %d and gave no reason."), Code)
		: FString(TEXT("it crashed, or the system ended it, as it does when the computer runs out of memory."));
	Forget();
	return EState::Ended;
}

void FPurrLocalServer::Stop()
{
	if (!Process.IsValid())
	{
		return;
	}
	IFileManager::Get().Delete(*(Folder / Goes), false, true, true);
	for (const double Until = FPlatformTime::Seconds() + EndsWithin; FPlatformProcess::IsProcRunning(Process) && FPlatformTime::Seconds() < Until;)
	{
		Hear(); // Else it may wait for room in the pipe
		FPlatformProcess::Sleep(0.01f);
	}
	if (FPlatformProcess::IsProcRunning(Process))
	{
		FPlatformProcess::TerminateProc(Process, true);
	}
	Forget();
}

void FPurrLocalServer::Forget()
{
	if (Process.IsValid())
	{
		FPlatformProcess::CloseProc(Process);
	}
	Process.Reset();
	if (Read || Write)
	{
		FPlatformProcess::ClosePipe(Read, Write);
	}
	Read = Write = nullptr;
	Said.Reset();
	Last.Reset();
	bListens = false;
}
