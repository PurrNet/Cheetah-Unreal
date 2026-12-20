#include "PurrToolchain.h"

#include "Async/Async.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "PurrEditorSettings.h"
#include "PurrModule.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#if !PLATFORM_WINDOWS
#include <sys/stat.h>
#endif

namespace
{
	const TCHAR* SourceVariable = TEXT("PURR_RELEASES");   // Where the archives are, in place of the release's `source`
	const TCHAR* FolderVariable = TEXT("PURR_TOOLCHAINS"); // The folder fetched purrs are kept in, in place of the user's own
	const TCHAR* Setting = TEXT("Editor Preferences > Plugins > PurrNet Cheetah > Purr Path");
	constexpr int32 Attempts = 6;

	IPlatformFile& Files()
	{
		return FPlatformFileManager::Get().GetPlatformFile();
	}

	// As .NET's LocalApplicationData names it, so the Unity package's purr and this plugin's are one folder
	FString LocalData()
	{
#if PLATFORM_WINDOWS
		return FPlatformMisc::GetEnvironmentVariable(TEXT("LOCALAPPDATA"));
#else
#if PLATFORM_LINUX
		const FString Xdg = FPlatformMisc::GetEnvironmentVariable(TEXT("XDG_DATA_HOME"));
		if (!Xdg.IsEmpty())
		{
			return Xdg;
		}
#endif
		return FPlatformMisc::GetEnvironmentVariable(TEXT("HOME")) / TEXT(".local/share");
#endif
	}

	// curl, which ships with Windows 10, macOS and Linux's desktops
	FString Curl()
	{
#if PLATFORM_WINDOWS
		return FPlatformMisc::GetEnvironmentVariable(TEXT("SystemRoot")) / TEXT("System32/curl.exe");
#else
		return TEXT("/usr/bin/curl");
#endif
	}

	// The last answer's status, of the headers curl wrote: each redirect's are there before it. 0 for none
	int32 StatusOf(const FString& Headers)
	{
		TArray<FString> Lines;
		FFileHelper::LoadFileToStringArray(Lines, *Headers);
		for (int32 i = Lines.Num() - 1; i >= 0; i--)
		{
			FString Left, Right;
			if (Lines[i].StartsWith(TEXT("HTTP/")) && Lines[i].Split(TEXT(" "), &Left, &Right))
			{
				return FCString::Atoi(*Right);
			}
		}
		return 0;
	}
}

FString FPurrToolchain::HostName()
{
#if PLATFORM_CPU_ARM_FAMILY
	const TCHAR* Cpu = TEXT("arm64");
#else
	const TCHAR* Cpu = TEXT("x64");
#endif
	const TCHAR* System = PLATFORM_WINDOWS ? TEXT("windows") : PLATFORM_MAC ? TEXT("macos") : TEXT("linux");
	return FString(System) + TEXT("-") + Cpu;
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

FPurrToolchain::FPurrToolchain(const FString& Release, const FString& InVersion, const FString& InHost)
	: Version(InVersion)
	, Host(InHost)
{
	if (Release.TrimStartAndEnd().IsEmpty())
	{
		return;
	}
	TSharedPtr<FJsonObject> Read;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Release), Read) || !Read)
	{
		Phase = EPhase::Missing;
		Words = FString::Printf(TEXT("Can't read the plugin's purr.json. Install the plugin again, or set %s."), Setting);
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>* Archives = nullptr;
	if (!Read->TryGetArrayField(TEXT("archives"), Archives) || Archives->IsEmpty())
	{
		return;
	}
	TSharedPtr<FJsonObject> Archive;
	// An x64 purr runs on Windows on Arm
	for (const FString& Wanted : { Host, Host == TEXT("windows-arm64") ? FString(TEXT("windows-x64")) : Host })
	{
		for (const TSharedPtr<FJsonValue>& One : *Archives)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			FString Its;
			if (!Archive && One->TryGetObject(Object) && (*Object)->TryGetStringField(TEXT("host"), Its) && Its == Wanted)
			{
				Archive = *Object;
			}
		}
	}
	if (!Archive)
	{
		Phase = EPhase::Missing;
		Words = FString::Printf(TEXT("purr %s has no release for this system (%s). Build purr from source and set %s to it."), *Version, *Host, Setting);
		return;
	}
	FString Name;
	Archive->TryGetStringField(TEXT("name"), Name);
	Archive->TryGetStringField(TEXT("sha256"), Hash);
	Archive->TryGetNumberField(TEXT("bytes"), Bytes);
	Hash = Hash.TrimStartAndEnd().ToLower();
	if (Hash.Len() != 64 || Bytes <= 0 || Name.IsEmpty() || Name.Contains(TEXT("/")) || Name.Contains(TEXT("\\")))
	{
		Phase = EPhase::Missing;
		Words = FString::Printf(TEXT("The plugin's purr.json has an invalid archive for %s. Install the plugin again, or set %s."), *Host, Setting);
		return;
	}
	FString Source = FPlatformMisc::GetEnvironmentVariable(SourceVariable);
	if (Source.IsEmpty())
	{
		Read->TryGetStringField(TEXT("source"), Source);
	}
	Source.RemoveFromEnd(TEXT("/"));
	Url = Source.Contains(TEXT("{name}")) ? Source.Replace(TEXT("{version}"), *Version).Replace(TEXT("{name}"), *Name)
		: FString::Printf(TEXT("%s/v%s/%s"), *Source, *Version, *Name);
	FString Root = FPlatformMisc::GetEnvironmentVariable(FolderVariable);
	if (Root.IsEmpty())
	{
		Root = LocalData() / TEXT("PurrNet/Cheetah/purr");
	}
	FPaths::NormalizeDirectoryName(Root);
	Folder = Root / FString::Printf(TEXT("%s-%s"), *Version, *Hash.Left(12));
	// What is half fetched is one project's own: two editors that fetch one version write two, and the first to finish
	// makes the folder
	const FString Mark = FMD5::HashAnsiString(*FPaths::ConvertRelativePathToFull(FPaths::ProjectDir())).Left(8);
	Part = Folder + TEXT(".") + Mark + TEXT(".part");
	Unpacked = Folder + TEXT(".") + Mark + TEXT(".unpacking");
	Phase = Files().FileExists(*GetCommand()) ? EPhase::Ready : EPhase::Idle;
}

FString FPurrToolchain::FindPurr(FString* Why)
{
	const FPurrToolchain& Own = The();
	// The plugin's C++ and the purr that reads it are one release's: one the developer names is held to its version
	const FString Wanted = Own.GetPhase() == EPhase::None ? FString() : Own.Version;
	const FString Set = GetDefault<UPurrEditorSettings>()->PurrPath.FilePath;
	const FString Variable = FPlatformMisc::GetEnvironmentVariable(TEXT("PURR"));
	if (!Set.IsEmpty() || !Variable.IsEmpty())
	{
		const FString Named = Set.IsEmpty() ? Variable : Set;
		FString Said;
		if (!Fits(Wanted, Wanted.IsEmpty() ? FString() : VersionOf(Named), Named,
				Set.IsEmpty() ? TEXT("The environment variable PURR") : TEXT("Editor Preferences > Plugins > PurrNet Cheetah > Purr Path"), Said))
		{
			if (Why) *Why = Said;
			return FString();
		}
		return Named;
	}
	if (Own.GetPhase() != EPhase::None)
	{
		return Own.GetPhase() == EPhase::Ready ? Own.GetCommand() : FString();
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

bool FPurrToolchain::Fits(const FString& Wanted, const FString& Has, const FString& Purr, const TCHAR* Where, FString& Why)
{
	FString Numbers = Wanted;
	Wanted.Split(TEXT("-"), &Numbers, nullptr);
	if (Wanted.IsEmpty() || Has.IsEmpty() || Has == Wanted || Has == Numbers + TEXT("-dev")) // One that doesn't say is the build's to fail on
	{
		return true;
	}
	Why = FString::Printf(TEXT("%s points to %s (purr %s), but this plugin needs purr %s. Set it to a purr %s, or clear it to use the plugin's own."),
		Where, *Purr, *Has, *Wanted, *Wanted);
	return false;
}

FString FPurrToolchain::VersionOf(const FString& Purr)
{
	static TMap<FString, FString> Known;
	const FFileStatData Stat = Files().GetStatData(*Purr);
	if (!Stat.bIsValid || Stat.bIsDirectory)
	{
		return FString();
	}
	const FString Stamp = FString::Printf(TEXT("%s|%lld|%lld"), *Purr, Stat.FileSize, Stat.ModificationTime.GetTicks());
	if (const FString* Had = Known.Find(Stamp))
	{
		return *Had;
	}
	int32 Code = 0;
	FString Out, Err;
	FString Said;
	// "purr 0.3.0", or "purr 0.3.0 (a channel)", on its first line
	if (FPlatformProcess::ExecProcess(*Purr, TEXT("--version"), &Code, &Out, &Err))
	{
		FString First = Out, Rest;
		Out.Split(TEXT("\n"), &First, &Rest);
		TArray<FString> Words;
		First.TrimStartAndEnd().ParseIntoArrayWS(Words);
		if (Words.Num() >= 2 && Words[0] == TEXT("purr") && FChar::IsDigit(Words[1][0]))
		{
			Said = Words[1];
		}
	}
	return Known.Add(Stamp, Said);
}

void FPurrToolchain::Begin()
{
	const EPhase Now = Phase;
	if (Now == EPhase::None || Now == EPhase::Missing || Now == EPhase::Fetching)
	{
		return;
	}
	if (Files().FileExists(*GetCommand()))
	{
		Phase = EPhase::Ready;
		return;
	}
	if (Running.IsValid())
	{
		Running.Wait();
	}
	Words.Reset();
	if (!FPurrModule::Native(Words)) // Loaded here: the fetch's thread only calls it
	{
		Phase = EPhase::Failed;
		return;
	}
	bStop = false;
	Got = 0;
	Phase = EPhase::Fetching;
	Running = Async(EAsyncExecution::Thread, [this]
	{
		const FString Said = Fetch();
		if (!bStop && !Said.IsEmpty())
		{
			Words = FString::Printf(TEXT("Couldn't download purr %s, which builds the game: %s. Press Play to try again. Or download %s, "
				"unpack it as the folder %s, or set %s."), *Version, *Said, *Url, *Folder, Setting);
		}
		Phase = bStop ? EPhase::Idle : Said.IsEmpty() ? EPhase::Ready : EPhase::Failed;
	});
}

void FPurrToolchain::Stop()
{
	bStop = true;
	if (Running.IsValid())
	{
		Running.Wait();
	}
}

// False where it was stopped meanwhile
bool FPurrToolchain::Wait(float Seconds) const
{
	for (const double Until = FPlatformTime::Seconds() + Seconds; FPlatformTime::Seconds() < Until && !bStop;)
	{
		FPlatformProcess::Sleep(0.02f);
	}
	return !bStop;
}

FString FPurrToolchain::Fetch()
{
	if (!Files().CreateDirectoryTree(*FPaths::GetPath(Folder)))
	{
		return FString::Printf(TEXT("can't create %s"), *FPaths::GetPath(Folder));
	}
	TArray64<uint8> Zip;
	// An archive that isn't the one named is fetched once more from its start: what was kept of an earlier fetch may be
	// of another file
	for (int32 Whole = 0;; Whole++)
	{
		const FString Said = Download();
		if (!Said.IsEmpty() || bStop)
		{
			return Said;
		}
		if (!FFileHelper::LoadFileToArray(Zip, *Part))
		{
			return FString::Printf(TEXT("can't read %s"), *Part);
		}
		uint8 Digest[32];
		FString Why;
		FPurrModule::Native(Why)->sha256(Zip.GetData(), uint64(Zip.Num()), Digest);
		const FString Its = BytesToHexLower(Digest, sizeof Digest);
		if (Its == Hash)
		{
			break;
		}
		Files().DeleteFile(*Part);
		Got = 0;
		if (Whole == 1)
		{
			return FString::Printf(TEXT("%s has the wrong SHA-256, %s instead of %s"), *Url, *Its, *Hash);
		}
	}
	FString Said = Unpack(Zip);
	if (Said.IsEmpty() && !bStop && !Files().FileExists(*(Unpacked / TEXT("bin") / Executable())))
	{
		Said = FString::Printf(TEXT("%s has no bin/%s, so it isn't purr for this system"), *Url, Executable());
	}
	if (Said.IsEmpty() && !bStop)
	{
		Said = Place();
	}
	if (!Said.IsEmpty() || bStop)
	{
		Files().DeleteDirectoryRecursively(*Unpacked);
		return Said;
	}
	Files().DeleteFile(*Part);
	return FString();
}

// The archive into the .part file, from where it ends
FString FPurrToolchain::Download()
{
	int32 Failures = 0;
	while (!bStop)
	{
		int64 Have = FMath::Max<int64>(Files().FileSize(*Part), 0);
		if (Have > Bytes)
		{
			Files().DeleteFile(*Part);
			Have = 0;
		}
		Got = Have;
		if (Have == Bytes)
		{
			return FString();
		}
		bool bAgain = false;
		const FString Said = Ask(Have, bAgain);
		if (Said.IsEmpty())
		{
			continue;
		}
		if (!bAgain || bStop)
		{
			return Said;
		}
		// What counts is asks that gain nothing
		Failures = Files().FileSize(*Part) > Have ? 0 : Failures + 1;
		if (Failures >= Attempts)
		{
			return FString::Printf(TEXT("%s (tried %d times)"), *Said, Attempts);
		}
		Wait(RetrySeconds * float(1 << FMath::Clamp(Failures - 1, 0, 2)));
	}
	return FString();
}

// One ask for the archive from Have on. Empty where curl says it all came; bAgain where asking again may pass
FString FPurrToolchain::Ask(int64 Have, bool& bAgain)
{
	const FString Headers = Part + TEXT(".headers");
	// Never from https to anything else
	const TCHAR* Allowed = Url.StartsWith(TEXT("https://")) ? TEXT("=https") : TEXT("=http,https");
	FString Line = FString::Printf(TEXT("-q -s -f -L --max-redirs 8 --proto %s --proto-redir %s -A PurrNet-Cheetah --connect-timeout 30 "
		"--speed-limit 1 --speed-time 30 -D \"%s\" -o \"%s\""), Allowed, Allowed, *Headers, *Part);
	if (Have > 0)
	{
		Line += FString::Printf(TEXT(" -C %lld"), Have);
	}
	Line += FString::Printf(TEXT(" \"%s\""), *Url);
	FProcHandle Process = FPlatformProcess::CreateProc(*Curl(), *Line, false, true, true, nullptr, 0, nullptr, nullptr);
	if (!Process.IsValid())
	{
		return FString::Printf(TEXT("can't start %s, which downloads it"), *Curl());
	}
	while (FPlatformProcess::IsProcRunning(Process))
	{
		FPlatformProcess::Sleep(0.02f);
		Got = FMath::Max<int64>(Files().FileSize(*Part), 0);
		if (bStop || Got > Bytes)
		{
			FPlatformProcess::TerminateProc(Process, true);
			FPlatformProcess::WaitForProc(Process);
		}
	}
	int32 Code = -1;
	FPlatformProcess::GetProcReturnCode(Process, &Code);
	FPlatformProcess::CloseProc(Process);
	const int32 Status = StatusOf(Headers);
	Files().DeleteFile(*Headers);
	if (bStop)
	{
		return TEXT("stopped");
	}
	Got = FMath::Max<int64>(Files().FileSize(*Part), 0);
	if (Got > Bytes)
	{
		Files().DeleteFile(*Part);
		return FString::Printf(TEXT("%s is longer than the expected %lld bytes"), *Url, Bytes);
	}
	bAgain = true;
	switch (Code)
	{
	case 0:
		return Got == Bytes ? FString() : FString::Printf(TEXT("%s ended after %lld of %lld bytes"), *Url, Got.load(), Bytes);
	case 22: // An answer that isn't the file
		if (Status == 416)
		{
			Files().DeleteFile(*Part); // What is kept isn't a start of the file there
			return FString::Printf(TEXT("%s can't be resumed from byte %lld"), *Url, Have);
		}
		bAgain = Status == 408 || Status == 429 || Status >= 500;
		return Status == 404 ? FString::Printf(TEXT("%s isn't there (404), so that release may have been removed"), *Url)
			: FString::Printf(TEXT("%s answered with HTTP %d"), *Url, Status);
	case 33: // A server that can't go on from a byte is asked for the whole file
		Files().DeleteFile(*Part);
		return FString::Printf(TEXT("%s can't be resumed from byte %lld"), *Url, Have);
	case 1:
		bAgain = false;
		return FString::Printf(TEXT("%s isn't https, or redirects to what isn't"), *Url);
	case 23:
		bAgain = false;
		return FString::Printf(TEXT("can't write %s. Check that the disk has room"), *Part);
	case 47:
		bAgain = false;
		return FString::Printf(TEXT("%s redirects too many times"), *Url);
	case 5:
	case 6:
		return FString::Printf(TEXT("can't reach %s (unknown host name)"), *Url);
	case 7:
		return FString::Printf(TEXT("can't reach %s (connection refused)"), *Url);
	case 28:
		return FString::Printf(TEXT("%s stopped answering for 30 seconds"), *Url);
	case 35:
	case 60:
		return FString::Printf(TEXT("%s has no secure connection this system trusts"), *Url);
	default:
		return FString::Printf(TEXT("%s ended after %lld of %lld bytes (curl's error %d)"), *Url, Got.load(), Bytes, Code);
	}
}

// The archive into the .unpacking folder, which nothing else reads
FString FPurrToolchain::Unpack(const TArray64<uint8>& Zip)
{
	Files().DeleteDirectoryRecursively(*Unpacked);
	char Why[1280] = "";
	FString None;
	const bool bDone = FPurrModule::Native(None)->unpack(Zip.GetData(), uint64(Zip.Num()),
		[](void* User, const char* Name, const uint8_t* Data, uint64_t Size)
		{
			const FPurrToolchain& Self = *static_cast<const FPurrToolchain*>(User);
			const FString To = Self.Unpacked / UTF8_TO_TCHAR(Name);
			if (Self.bStop || !Files().CreateDirectoryTree(*FPaths::GetPath(To)))
			{
				return false;
			}
			const TUniquePtr<IFileHandle> Out(Files().OpenWrite(*To));
			const bool bWritten = Out && Out->Write(Data, int64(Size));
#if !PLATFORM_WINDOWS
			if (FCStringAnsi::Strncmp(Name, "bin/", 4) == 0) // A program stays one
			{
				chmod(TCHAR_TO_UTF8(*To), 0755);
			}
#endif
			return bWritten;
		},
		this, Why, sizeof Why);
	return bDone ? FString() : FString::Printf(TEXT("%s %s"), *Url, UTF8_TO_TCHAR(Why));
}

// The unpacked folder becomes purr's in one step, so a folder of that name is whole. Another editor may have made it
// meanwhile, and a virus scanner may hold a file of this one for a moment
FString FPurrToolchain::Place()
{
	for (int32 Tries = 0; Tries < 41; Tries++)
	{
		if (Files().FileExists(*GetCommand()))
		{
			Files().DeleteDirectoryRecursively(*Unpacked);
			return FString();
		}
		Files().DeleteDirectoryRecursively(*Folder); // Without its purr this didn't make it: one made by hand and left half
		if (Files().MoveFile(*Folder, *Unpacked))
		{
			return FString();
		}
		if (!Wait(0.25f))
		{
			return TEXT("stopped");
		}
	}
	return FString::Printf(TEXT("can't rename %s to %s"), *Unpacked, *Folder);
}
