#include "PurrConsensus.h"

#include "Containers/Ticker.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PurrBuildRun.h"
#include "PurrTargets.g.h"
#include "PurrToolchain.h"

namespace
{
	const TCHAR* PublisherVariable = TEXT("PURR_CONSENSUS_PUBLISHER_TOKEN"); // From the project's Relay page, for a build machine

	// The key of the account the PurrNet plugin keeps (PurrNetSite.cpp), empty when signed out
	FString AccountKey()
	{
		const FString Folder = FPlatformMisc::GetEnvironmentVariable(TEXT("PURRNET_CONFIG"));
		FString Key;
		FFileHelper::LoadFileToString(Key, *((Folder.IsEmpty() ? FString(FPlatformProcess::UserSettingsDir()) / TEXT("PurrNet") : Folder) / TEXT("unreal-account.txt")),
			FFileHelper::EHashOptions::None, FILEREAD_Silent);
		return Key.TrimStartAndEnd();
	}

	FString HowToSignIn()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("PurrNet"));
		return Plugin && Plugin->IsEnabled()
			? TEXT("Sign in with Tools > PurrNet > PurrNet Packages as a member of this project, and try again.")
			: TEXT("The PurrNet plugin, which signs in to purrnet.dev, isn't on in this project. Get it from purrnet.dev/packages into the project's Plugins folder, sign in with Tools > PurrNet > PurrNet Packages, and try again.");
	}

	// One purr register. It's handed the account's key on its input, or takes the publisher token out of its environment itself
	bool Start(FPurrProgram& Program, const FString& Project, const FString& Words, bool bPublishes)
	{
		return Program.Start(FPurrToolchain::FindPurr(), FString::Printf(TEXT("register %s --project \"%s\"%s"), *Words, *Project.Replace(TEXT("\""), TEXT("")),
			bPublishes ? TEXT("") : TEXT(" --token-stdin")), bPublishes ? FString() : AccountKey() + TEXT("\n"));
	}

	FString Words(const FPurrSaid& One)
	{
		return One.Notes.Num() ? One.Text + TEXT("\n") + FString::Join(One.Notes, TEXT("\n")) : One.Text;
	}

	// Why the build isn't registered: purr's Word for it, and what to do, by the settings' own names. Word is empty once it
	// is, and this is what purr warns of, empty for nothing
	FString Said(FPurrProgram& Program, FString& Word)
	{
		FString Output;
		if (Program.End(Output))
		{
			return FString::JoinBy(Program.Messages(), TEXT("\n"), Words);
		}
		const FPurrSaid* Why = Program.Messages().FindByPredicate([](const FPurrSaid& One) { return One.bError && !One.Code.IsEmpty(); });
		Word = Why ? Why->Code : FString(TEXT("purr"));
		if (!Why)
		{
			return FString::Printf(TEXT("purr register ended with %d:\n%s\n"), Program.ExitCode(), *Output.TrimStartAndEnd());
		}
		return Word == TEXT("sign-in") ? HowToSignIn()
			: Word == TEXT("project") ? FString(TEXT("Put the public key of your purrnet.dev project in Project Settings > Plugins > PurrNet Cheetah > Project Key. It starts with pk_pub_."))
			: Word == TEXT("players") ? FString(TEXT("Consensus takes 2 to 64 players. Set Project Settings > Plugins > PurrNet Cheetah > Max Players to a number from 2 to 64 and build the game again, or set Hosting Mode there to Player Hosted."))
			: Words(*Why);
	}

	const TCHAR* const NotStarted = TEXT("purr, which registers it, couldn't be started. The Output Log says how to set it.");
}

void FPurrConsensus::Register(const FString& Project, const FString& Build, int32 Players, TFunction<void(const FString&)> Then)
{
	const TSharedRef<FPurrProgram> Program = MakeShared<FPurrProgram>();
	if (!Start(*Program, Project, FString::Printf(TEXT("%s --players %d"), *Build, Players), false))
	{
		Then(NotStarted);
		return;
	}
	FTSTicker::GetCoreTicker().AddTicker(TEXT("PurrRegister"), 0, [Program, Then = MoveTemp(Then)](float)
	{
		if (Program->Runs())
		{
			return true;
		}
		FString Word;
		const FString Why = Said(*Program, Word);
		Then(Word.IsEmpty() ? FString() : Why);
		return false;
	});
}

FString FPurrConsensus::RegisterPackaged(const FString& Project, const FString& Built, const FString& Source, const FString& System, bool& bRegistered)
{
	FPurrProgram Program;
	bRegistered = false;
	if (!Start(Program, Project, FString::Printf(TEXT("\"%s\" --platform %s --replay \"%s\""), *FPaths::ConvertRelativePathToFull(Built),
		*FPurrTarget::SystemOf(System), *FPaths::ConvertRelativePathToFull(Source)),
		IsRunningCommandlet() && !FPlatformMisc::GetEnvironmentVariable(PublisherVariable).IsEmpty()))
	{
		return NotStarted;
	}
	while (Program.Runs())
	{
		FPlatformProcess::Sleep(0.01f);
	}
	FString Word;
	const FString Why = Said(Program, Word);
	bRegistered = Word.IsEmpty() || Word == TEXT("replay");
	return Why;
}
