#include "PurrToolchain.h"

#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PurrEditorSettings.h"
#include "PurrModule.h"

namespace
{
	IPlatformFile& Files()
	{
		return FPlatformFileManager::Get().GetPlatformFile();
	}

	const purr_unreal_api* Native()
	{
		FString Why;
		return FPurrModule::Native(Why);
	}
}

const TCHAR* FPurrToolchain::Executable()
{
	return PLATFORM_WINDOWS ? TEXT("purr.exe") : TEXT("purr");
}

FPurrToolchain& FPurrToolchain::The()
{
	static const TUniquePtr<FPurrToolchain> Own = []
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("Purr"));
		FString Release;
		FFileHelper::LoadFileToString(Release, *(Plugin->GetBaseDir() / TEXT("purr.json")), FFileHelper::EHashOptions::None, FILEREAD_Silent);
		return MakeUnique<FPurrToolchain>(Release, Plugin->GetDescriptor().VersionName);
	}();
	return *Own;
}

FPurrToolchain::FPurrToolchain(const FString& Release, const FString& InVersion, float RetrySeconds)
	: Version(InVersion)
{
	if (Release.TrimStartAndEnd().IsEmpty())
	{
		return;
	}
	if (const purr_unreal_api* Api = FPurrModule::Native(Broken))
	{
		Get = Api->get_open(TCHAR_TO_UTF8(*Release), TCHAR_TO_UTF8(*Version), uint32(RetrySeconds * 1000.0f));
	}
}

FPurrToolchain::~FPurrToolchain()
{
	if (Get)
	{
		Native()->get_close(Get);
	}
}

FPurrToolchain::EPhase FPurrToolchain::Read(FString* Words, float* Progress) const
{
	if (!Get)
	{
		if (Words) *Words = Broken;
		return Broken.IsEmpty() ? EPhase::None : EPhase::Failed;
	}
	uint64_t Got = 0, Bytes = 0;   // The C header's type: on Linux Unreal's uint64 is another one
	char Said[4096] = "";
	const uint32 Phase = Native()->get_read(Get, &Got, &Bytes, Said, sizeof Said);
	if (Words) *Words = UTF8_TO_TCHAR(Said);
	if (Progress) *Progress = Bytes ? float(double(Got) / double(Bytes)) : 0.0f;
	return EPhase(Phase);
}

FPurrToolchain::EPhase FPurrToolchain::GetPhase() const
{
	return Read(nullptr, nullptr);
}

FString FPurrToolchain::GetWords() const
{
	FString Words;
	Read(&Words, nullptr);
	return Words;
}

float FPurrToolchain::GetProgress() const
{
	float Progress = 0.0f;
	Read(nullptr, &Progress);
	return Progress;
}

FString FPurrToolchain::GetFolder() const
{
	return Get ? UTF8_TO_TCHAR(Native()->get_folder(Get)) : FString();
}

FString FPurrToolchain::GetCommand() const
{
	return Get ? UTF8_TO_TCHAR(Native()->get_command(Get)) : FString();
}

void FPurrToolchain::Begin()
{
	if (Get)
	{
		Native()->get_begin(Get);
	}
}

void FPurrToolchain::Stop()
{
	if (Get)
	{
		Native()->get_stop(Get);
	}
}

// What the environment names is for this run, as a build server's or a test's is: before the preferences'
FString FPurrToolchain::Named(const TCHAR*& Variable)
{
	for (const TCHAR* One : { TEXT("PURR_COMMAND"), TEXT("PURR") })
	{
		const FString Purr = FPlatformMisc::GetEnvironmentVariable(One);
		if (!Purr.IsEmpty())
		{
			Variable = One;
			return Purr;
		}
	}
	Variable = nullptr;
	return GetDefault<UPurrEditorSettings>()->PurrPath.FilePath;
}

bool FPurrToolchain::IsNamed()
{
	const TCHAR* Variable;
	return !Named(Variable).IsEmpty();
}

FString FPurrToolchain::FindPurr(FString* Why)
{
	const FPurrToolchain& Own = The();
	const TCHAR* Variable;
	const FString Chosen = Named(Variable);
	if (!Chosen.IsEmpty())
	{
		FString Said;
		const bool bFits = Own.Fits(Chosen, Variable, Said);
		if (Why) *Why = Said;
		return bFits ? Chosen : FString();
	}
	const EPhase Phase = Own.GetPhase();
	if (Phase != EPhase::None)
	{
		return Phase == EPhase::Ready ? Own.GetCommand() : FString();
	}
	TArray<FString> Places;
	FPlatformMisc::GetEnvironmentVariable(TEXT("PATH")).ParseIntoArray(Places, FPlatformMisc::GetPathVarDelimiter());
	for (const FString& At : Places)
	{
		if (Files().FileExists(*(At / Executable())))
		{
			return At / Executable();
		}
	}
	return FString();
}

bool FPurrToolchain::Fits(const FString& Purr, const TCHAR* Variable, FString& Why) const
{
	static TMap<FString, FString> Known; // What each said, empty where it fits
	const FFileStatData Stat = Files().GetStatData(*Purr);
	if (Get && (!Stat.bIsValid || Stat.bIsDirectory) && !FPaths::GetPath(Purr).IsEmpty()) // A bare name is the PATH's to have
	{
		char Said[2048] = "";
		Native()->get_other(Get, Variable ? TCHAR_TO_UTF8(Variable) : nullptr, TCHAR_TO_UTF8(*Purr), nullptr, Said, sizeof Said);
		Why = UTF8_TO_TCHAR(Said);
		return false;
	}
	if (!Get || !Stat.bIsValid || GetPhase() == EPhase::None)
	{
		return true;
	}
	const FString Stamp = FString::Printf(TEXT("%s|%s|%s|%lld|%lld"), *Version, Variable ? Variable : TEXT(""), *Purr, Stat.FileSize, Stat.ModificationTime.GetTicks());
	const FString* Had = Known.Find(Stamp);
	if (!Had)
	{
		int32 Code = 0;
		FString Out, Err;
		char Said[2048] = "";
		// One that can't be started is the build's to fail on
		if (FPlatformProcess::ExecProcess(*Purr, *(TEXT("--for ") + Version), &Code, &Out, &Err) && Code != 0)
		{
			Native()->get_other(Get, Variable ? TCHAR_TO_UTF8(Variable) : nullptr, TCHAR_TO_UTF8(*Purr), TCHAR_TO_UTF8(*Out), Said, sizeof Said);
		}
		Had = &Known.Add(Stamp, UTF8_TO_TCHAR(Said));
	}
	Why = *Had;
	return Why.IsEmpty();
}
