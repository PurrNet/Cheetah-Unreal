#include "PurrEdits.h"

#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/Notifications/NotificationManager.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "PurrBuildRun.h"
#include "PurrModule.h"
#include "PurrShared.h"
#include "PurrToolchain.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SWindow.h"

#define LOCTEXT_NAMESPACE "Purr"

namespace
{
	enum EEvent : uint32 { Hold = 1, Release = 2, Asks = 3, Builds_ = 4, Swaps = 5, Drops = 6, Notes = 7, Warns = 8 }; // purr/share.h's
	enum EWord : uint32 { Accept = 1, Decline = 2, Offers = 3, Ready = 4, Failed = 5, Applied = 6 };
	constexpr int32 IdentitySize = 64;
	constexpr int32 KeptMost = 4;        // A match takes the newest, or one just built for it
	constexpr int32 BuildsMost = 32;
	constexpr uint32 Head = 0x31455550;  // PUE1, before an edit
	constexpr uint32 Largest = 32u << 20; // What one may unpack to
	const TCHAR* Only = TEXT("and only the code inside methods can change while others are in the match");
	const TCHAR* Suffix = PLATFORM_WINDOWS ? TEXT(".dll") : PLATFORM_MAC ? TEXT(".dylib") : TEXT(".so");

	FString Place(const TCHAR* Name)
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectIntermediateDir() / TEXT("PurrPlay") / Name);
	}

	FString TextOf(TConstArrayView<uint8> Bytes)
	{
		return FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Bytes.GetData()), Bytes.Num());
	}

	// The newest of game-1.dll, game-2.dll and on in a folder
	FString Newest_(const FString& Folder, const TCHAR* Start, const FString& End)
	{
		TArray<FString> Names;
		IFileManager::Get().FindFiles(Names, *(Folder / FString(Start) + TEXT("*") + End), true, false);
		int32 Best = 0;
		for (const FString& Name : Names)
		{
			const FString Number = Name.Mid(FCString::Strlen(Start)).LeftChop(End.Len());
			Best = Number.IsNumeric() ? FMath::Max(Best, FCString::Atoi(*Number)) : Best;
		}
		return Best ? Folder / FString::Printf(TEXT("%s%d%s"), Start, Best, *End) : FString();
	}

	void Put(TArray<uint8>& To, TConstArrayView<uint8> Bytes)
	{
		const uint32 Size = uint32(Bytes.Num());
		To.Append(reinterpret_cast<const uint8*>(&Size), sizeof Size);
		To.Append(Bytes.GetData(), Bytes.Num());
	}

	bool Take(TConstArrayView<uint8>& From, TConstArrayView<uint8>& Out)
	{
		uint32 Size = 0;
		if (From.Num() < int32(sizeof Size))
		{
			return false;
		}
		FMemory::Memcpy(&Size, From.GetData(), sizeof Size);
		From = From.RightChop(sizeof Size);
		if (Size > uint32(From.Num()))
		{
			return false;
		}
		Out = From.Left(int32(Size));
		From = From.RightChop(int32(Size));
		return true;
	}
}

FPurrEdits::FPurrEdits() : Machine(FGuid::NewGuid().ToString()) {}
FPurrEdits::~FPurrEdits() = default;

FString FPurrEdits::AlwaysFile()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Purr/TakeHostEdits.txt"));
}

TSharedRef<FPurrEdits::FBuild> FPurrEdits::FBuild::Of(const FString& From, const FString& To, const FBuild* Before)
{
	const TSharedRef<FBuild> Is = MakeShared<FBuild>();
	FString Text;
	FFileHelper::LoadFileToString(Text, *(To / TEXT("gen/game_identity.c")), FFileHelper::EHashOptions::None, FILEREAD_Silent);
	FRegexMatcher Said(FRegexPattern(TEXT("#define PURR_SIMULATION_ID \"([0-9a-f]{64})\"")), Text);
	if (!Said.FindNext())
	{
		Is->Failure = TEXT("the build doesn't say its simulation's identity: use the same purr as the host");
		return Is;
	}
	Is->Identity = Said.GetCaptureGroup(1);
	FString Schema;
	FFileHelper::LoadFileToString(Schema, *(To / TEXT("schema.json")), FFileHelper::EHashOptions::None, FILEREAD_Silent);
	FRegexMatcher Hash(FRegexPattern(TEXT("\"hash\":\"([0-9A-F]+)\"")), Schema);
	Is->Layout = Hash.FindNext() ? Hash.GetCaptureGroup(1) : FString();
	if (const FString Pack = Newest_(To, TEXT("pack-"), FString()); !Pack.IsEmpty())
	{
		const FMD5Hash Of = FMD5Hash::HashFile(*Pack);
		Is->Pack.Append(Of.GetBytes(), Of.GetSize());
	}
	Is->Library = Newest_(To, TEXT("game-"), Suffix);
	TArray<FString> Found;
	IFileManager::Get().FindFilesRecursive(Found, *From, TEXT("*"), true, false);
	for (const FString& File : Found)
	{
		FString Name = File;
		FPaths::MakePathRelativeTo(Name, *(From / TEXT("")));
		// What is purr's own, and the lines of this machine's files, isn't built from
		if (Name.StartsWith(TEXT(".")) || Name.Contains(TEXT("/.")) || Name.EndsWith(TEXT(".map")) || Name.EndsWith(TEXT(".tmp")))
		{
			continue;
		}
		const TSharedPtr<TArray<uint8>> Bytes = MakeShared<TArray<uint8>>();
		FFileHelper::LoadFileToArray(*Bytes, *File, FILEREAD_Silent);
		const TSharedPtr<TArray<uint8>>* Had = Before ? Before->Files.Find(Name) : nullptr;
		Is->Files.Add(Name, Had && **Had == *Bytes ? *Had : Bytes); // One copy, however many builds have it
	}
	return Is;
}

FString FPurrEdits::FBuild::Unlike(const FBuild& Then) const
{
	const auto Same = [this, &Then](const TCHAR* Name)
	{
		const TSharedPtr<TArray<uint8>>* A = Files.Find(Name);
		const TSharedPtr<TArray<uint8>>* B = Then.Files.Find(Name);
		return A && B ? **A == **B : A == B;
	};
	if (!Same(TEXT("purr.packages")))
	{
		return FString::Printf(TEXT("the game's packages changed, %s"), Only);
	}
	if (Then.Layout != Layout || !Same(TEXT("game.fields")))
	{
		return FString::Printf(TEXT("the game's data changed (a UPROPERTY, a class, or an ON or COMMAND method), %s"), Only);
	}
	if (!Same(TEXT("level.purr")))
	{
		return FString::Printf(TEXT("the level, or an asset the match reads, changed, %s"), Only);
	}
	for (const TPair<FString, TSharedPtr<TArray<uint8>>>& One : Files)
	{
		const TSharedPtr<TArray<uint8>>* Was = Then.Files.Find(One.Key);
		if (!Was)
		{
			return FString::Printf(TEXT("%s is new, %s"), *One.Key, Only);
		}
		if (!One.Key.EndsWith(TEXT(".purr")) && **Was != *One.Value)
		{
			return FString::Printf(TEXT("%s, an asset the match reads, changed, %s"), *One.Key, Only);
		}
	}
	for (const TPair<FString, TSharedPtr<TArray<uint8>>>& One : Then.Files)
	{
		if (!Files.Contains(One.Key))
		{
			return FString::Printf(TEXT("%s is gone, %s"), *One.Key, Only);
		}
	}
	return Then.Pack == Pack ? FString() : FString::Printf(TEXT("an asset the match reads changed, %s"), Only);
}

TSharedPtr<FPurrEdits::FBuild> FPurrEdits::Find(const FString& Identity) const
{
	const TSharedPtr<FBuild>* Is = Builds.FindByPredicate([&Identity](const TSharedPtr<FBuild>& One) { return One->Identity == Identity; });
	return Is ? *Is : nullptr;
}

void FPurrEdits::Add(const TSharedRef<FBuild>& Build)
{
	Builds.RemoveAll([&Build](const TSharedPtr<FBuild>& One) { return One->Identity == Build->Identity; });
	Builds.Add(Build);
	if (Builds.Num() > BuildsMost)
	{
		Builds.RemoveAt(Builds[0]->Identity == Running ? 1 : 0);
	}
}

void FPurrEdits::Built(const FString& From, const FString& To)
{
	const TSharedRef<FBuild> Build = FBuild::Of(FPaths::ConvertRelativePathToFull(From), FPaths::ConvertRelativePathToFull(To), Newest.Get());
	if (!Build->Failure.IsEmpty())
	{
		return; // A match that asks for it says so
	}
	Newest = Build;
	Add(Build);
	Offer();
}

void FPurrEdits::Began(UPurrMatch& Its, const FString& Folder)
{
	if (!Newest || Folder != FPaths::ConvertRelativePathToFull(FPaths::GetPath(UPurrMatch::LevelFile())))
	{
		return; // Not Play's
	}
	Match = &Its;
	bHeld = false;
	Swapping.Reset();
	Kept.Reset();
	TArray<FString> Old;
	IFileManager::Get().FindFiles(Old, *(Place(TEXT("")) / TEXT("*")), false, true);
	for (const FString& One : Old)
	{
		if (One != TEXT("build")) // purr's own cache in it makes the next edit quick
		{
			IFileManager::Get().DeleteDirectory(*Place(*One), false, true);
		}
	}
	Match->ShareEdits(Machine, IFileManager::Get().FileExists(*AlwaysFile()));
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPurrEdits::Follow), 0.02f);
}

void FPurrEdits::Ended(UPurrMatch& Its)
{
	if (Match != &Its)
	{
		return;
	}
	FTSTicker::RemoveTicker(Ticker);
	Job.Reset();
	Dismiss();
	bHeld = false;
	Match = nullptr;
	if (Noted)
	{
		Noted->ExpireAndFadeout();
		Noted.Reset();
	}
}

bool FPurrEdits::Say(uint32 Word, FStringView Text)
{
	const FTCHARToUTF8 Bytes(Text.GetData(), Text.Len());
	return Match && Match->SayOfEdits(Word, MakeArrayView(reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length()));
}

void FPurrEdits::Told(UPurrMatch& Its, uint32 Event, TConstArrayView<uint8> Bytes)
{
	if (Match != &Its)
	{
		return;
	}
	switch (Event)
	{
	case Hold:
		bHeld = true;
		bOffered = false;
		Number = 0;
		Running = TextOf(Bytes);
		IFileManager::Get().DeleteDirectory(*Place(TEXT("game")), false, true);
		IFileManager::Get().MakeDirectory(*Place(TEXT("game")), true);
		Match->TakeBuildsFrom(Place(TEXT("game")));
		Offer(); // One saved before anyone came
		break;
	case Release:
		bHeld = false;
		Swapping.Reset();
		Job.Reset();
		Dismiss();
		Match->TakeBuildsFrom(FString()); // The project's newest build, and whoever is met next is asked about anew
		Match->ShareEdits(Machine, IFileManager::Get().FileExists(*AlwaysFile()));
		break;
	case Asks: Ask(); break;
	case Builds_: Build(TextOf(Bytes.Left(IdentitySize)), Bytes.RightChop(IdentitySize)); break;
	case Swaps: Swap(TextOf(Bytes)); break;
	case Drops: Job.Reset(); break;
	case Notes: Note(TextOf(Bytes)); break;
	case Warns: Warn(TextOf(Bytes)); break;
	default: break;
	}
}

// What the project has that the match its machine hosts hasn't, to every machine in it
void FPurrEdits::Offer()
{
	if (!Match || !bHeld || !Swapping.IsEmpty() || !Match->IsServer() || !Newest || (Newest->Identity == Running && !bOffered))
	{
		return;
	}
	if (Newest->Identity == Running) // Undone before every machine had it
	{
		bOffered = false;
		Say(Offers, Running);
		return;
	}
	const TSharedPtr<FBuild> Then = Find(Running);
	FString Why = Then ? Newest->Unlike(*Then) : FString(TEXT("this editor didn't build what the match runs: stop Play and press it again"));
	TArray<uint8> Changed;
	for (const TPair<FString, TSharedPtr<TArray<uint8>>>& One : Newest->Files)
	{
		if (Why.IsEmpty() && **Then->Files.Find(One.Key) != *One.Value)
		{
			const FTCHARToUTF8 Name(*One.Key);
			Put(Changed, MakeArrayView(reinterpret_cast<const uint8*>(Name.Get()), Name.Length()));
			Put(Changed, *One.Value);
		}
	}
	if (Why.IsEmpty() && Changed.IsEmpty())
	{
		Why = TEXT("a shared package's code changed, and only the project's own can while others are in the match");
	}
	if (Why.IsEmpty() && !Keep(*Newest))
	{
		Why = FString::Printf(TEXT("its library can't be copied to %s: check that the disk has room, and save again"), *Place(TEXT("")));
	}
	int32 Size = FCompression::CompressMemoryBound(NAME_Zlib, Changed.Num());
	const FTCHARToUTF8 Name(*Newest->Identity);
	const uint32 Said[2] = { Head, uint32(Changed.Num()) };
	TArray<uint8> Bytes;
	Bytes.Append(reinterpret_cast<const uint8*>(Name.Get()), Name.Length());
	Bytes.Append(reinterpret_cast<const uint8*>(Said), sizeof Said);
	const int32 Before = Bytes.Num();
	Bytes.AddUninitialized(Size);
	if (Why.IsEmpty() && !FCompression::CompressMemory(NAME_Zlib, Bytes.GetData() + Before, Size, Changed.GetData(), Changed.Num()))
	{
		Why = TEXT("it can't be compressed");
	}
	if (!Why.IsEmpty())
	{
		Warn(FString::Printf(TEXT("your edit waits and the match plays on without it: %s. It goes in once you are alone in the match, or in the next one."), *Why));
		return;
	}
	Bytes.SetNum(Before + Size);
	bOffered = Match->SayOfEdits(Offers, Bytes);
}

FString FPurrEdits::Lay(TConstArrayView<uint8> Bytes)
{
	const FString Malformed = TEXT("the host's edit can't be read: use the same version of the PurrNet Cheetah plugin as the host");
	if (!Job->Then)
	{
		return TEXT("this machine's editor didn't build what the match runs: stop Play, press it again and join");
	}
	// What another machine sent: names, which are looked up, and their text
	uint32 Said[2] = {};
	if (Bytes.Num() < int32(sizeof Said))
	{
		return Malformed;
	}
	FMemory::Memcpy(Said, Bytes.GetData(), sizeof Said);
	TArray<uint8> Whole;
	if (Said[0] != Head || Said[1] > Largest)
	{
		return Malformed;
	}
	Whole.SetNumUninitialized(int32(Said[1]));
	Bytes = Bytes.RightChop(sizeof Said);
	if (!FCompression::UncompressMemory(NAME_Zlib, Whole.GetData(), Whole.Num(), Bytes.GetData(), Bytes.Num()))
	{
		return Malformed;
	}
	TMap<FString, TSharedPtr<TArray<uint8>>> Files = Job->Then->Files;
	for (TConstArrayView<uint8> Left = Whole; Left.Num();)
	{
		TConstArrayView<uint8> Name, Text;
		if (!Take(Left, Name) || !Take(Left, Text))
		{
			return Malformed;
		}
		TSharedPtr<TArray<uint8>>* File = Files.Find(TextOf(Name));
		if (!File || !TextOf(Name).EndsWith(TEXT(".purr")))
		{
			return TEXT("the host changed a file this project doesn't have: sync both projects and join again");
		}
		*File = MakeShared<TArray<uint8>>(Text.GetData(), Text.Num());
	}
	// Named as the project's own folder, which purr calls the game by, with purr's cache in it from edit to edit
	Job->From = Place(TEXT("build")) / TEXT("PurrSource");
	Job->To = Place(TEXT("build")) / TEXT("Purr");
	TArray<FString> There;
	IFileManager::Get().FindFilesRecursive(There, *Job->From, TEXT("*"), true, false);
	for (const FString& File : There)
	{
		FString Name = File;
		FPaths::MakePathRelativeTo(Name, *(Job->From / TEXT("")));
		if (!Name.StartsWith(TEXT(".")) && !Name.Contains(TEXT("/.")) && !Files.Contains(Name))
		{
			IFileManager::Get().Delete(*File, false, true, true);
		}
	}
	for (const TPair<FString, TSharedPtr<TArray<uint8>>>& One : Files)
	{
		const FString File = Job->From / One.Key;
		TArray<uint8> Had;
		if (!(FFileHelper::LoadFileToArray(Had, *File, FILEREAD_Silent) && Had == *One.Value) && !FFileHelper::SaveArrayToFile(*One.Value, *File))
		{
			return FString::Printf(TEXT("the edit can't be written to %s: check that the disk has room"), *Job->From);
		}
	}
	return FString();
}

// The host's edit, built here over what the build the match runs was made of. The match gives one at a time
void FPurrEdits::Build(const FString& Identity, TConstArrayView<uint8> Bytes)
{
	Job.Emplace();
	Job->Identity = Identity;
	Job->Then = Find(Running);
	if (Kept.Contains(Identity))
	{
		Answer(FString());
		return;
	}
	FString Why = Lay(Bytes);
	const FString Purr = FPurrToolchain::FindPurr();
	if (Why.IsEmpty())
	{
		Job->Program = MakeUnique<FPurrProgram>();
		FString Words = FString::Printf(TEXT("unity \"%s\" -o \"%s\" --once --dev"), *Job->From, *Job->To);
		if (FPurrShared::HasPackages())
		{
			FString Project = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
			FPaths::NormalizeDirectoryName(Project);
			Words += FString::Printf(TEXT(" --project-packages \"%s\""), *Project);
		}
		if (Purr.IsEmpty() || !Job->Program->Start(Purr, Words))
		{
			Why = TEXT("this machine's editor can't run purr, which its Output Log says more of");
		}
	}
	if (!Why.IsEmpty())
	{
		Answer(Why);
	}
}

bool FPurrEdits::Follow(float)
{
	if (!Job || !Job->Program || Job->Program->Runs())
	{
		return true;
	}
	FString Output, Why;
	if (!Job->Program->End(Output))
	{
		Why = FString::Printf(TEXT("the edit didn't build: %s"), *Output.TrimStartAndEnd().Left(350));
	}
	else
	{
		const TSharedRef<FBuild> Is = FBuild::Of(Job->From, Job->To, Job->Then.Get());
		Why = !Is->Failure.IsEmpty() ? Is->Failure
			: Is->Identity != Job->Identity ? FString(TEXT("the edit builds another simulation here: sync both projects (a package, an asset or another purr can differ) and join again"))
			: Is->Unlike(*Job->Then);
		if (Why.IsEmpty() && !Keep(*Is))
		{
			Why = FString::Printf(TEXT("the edit can't be copied to %s: check that the disk has room"), *Place(TEXT("")));
		}
		if (Why.IsEmpty())
		{
			Add(Is);
		}
	}
	Answer(Why);
	return true;
}

void FPurrEdits::Answer(const FString& Why)
{
	const FString Identity = Job->Identity;
	Job.Reset();
	Why.IsEmpty() ? Say(Ready, Identity) : Say(Failed, Why); // Refused where the host has another by now
}

// A build's library where the match takes it from, whatever is built next
bool FPurrEdits::Keep(const FBuild& Build)
{
	if (Kept.Remove(Build.Identity) == 0 && (Build.Library.IsEmpty()
		|| IFileManager::Get().Copy(*(Place(*Build.Identity) / FString(TEXT("game")) + Suffix), *Build.Library, true, true) != COPY_OK))
	{
		return false;
	}
	Kept.Add(Build.Identity);
	for (int32 i = 0; Kept.Num() > KeptMost && i < Kept.Num();)
	{
		if (Kept[i] == Build.Identity || (Newest && Kept[i] == Newest->Identity))
		{
			i++;
			continue;
		}
		IFileManager::Get().DeleteDirectory(*Place(*Kept[i]), false, true);
		Kept.RemoveAt(i);
	}
	return true;
}

// Every machine has it, so it goes into the match. The match looks for a library by its name, so it gets that whole
void FPurrEdits::Swap(const FString& Identity)
{
	const FString Library = Place(TEXT("game")) / FString::Printf(TEXT("game-%d%s"), Number + 1, Suffix), Part = Library + TEXT(".tmp");
	IFileManager& Files = IFileManager::Get();
	if (!Kept.Contains(Identity) || Files.Copy(*Part, *(Place(*Identity) / FString(TEXT("game")) + Suffix), true, true) != COPY_OK || !Files.Move(*Library, *Part, true, true))
	{
		Say(Failed, FString::Printf(TEXT("the build can't be copied to %s: check that the disk has room"), *Place(TEXT("game"))));
		return;
	}
	Number++;
	Swapping = Identity;
}

void FPurrEdits::TookIn(UPurrMatch& Its, const FString& Why)
{
	if (Match != &Its || Swapping.IsEmpty())
	{
		return;
	}
	if (!Why.IsEmpty())
	{
		Swapping.Reset();
		Say(Failed, Why);
		return;
	}
	Running = Swapping;
	Swapping.Reset();
	bOffered = false;
	Say(Applied);
	Note(Match->IsServer() ? TEXT("your edit is in the match") : TEXT("the host's edit is in the match"));
	Offer(); // One saved meanwhile
}

void FPurrEdits::Ask()
{
	if (Asking || !FSlateApplication::IsInitialized())
	{
		return;
	}
	FNotificationInfo Info(LOCTEXT("TakeEdits", "The host changed the game's code. Run their edits on this machine?"));
	Info.SubText = LOCTEXT("TakeEditsTip", "Only accept from someone you trust: this compiles and runs their code on this machine. Your project's files stay as they are.");
	Info.bFireAndForget = false;
	Info.bUseThrobber = false;
	Info.WidthOverride = 460.0f;
	const auto Add = [this, &Info](const FText& Label, const FText& Tip, bool bYes, bool bAlways)
	{
		Info.ButtonDetails.Add(FNotificationButtonInfo(Label, Tip, FSimpleDelegate::CreateRaw(this, &FPurrEdits::Answered, bYes, bAlways), SNotificationItem::CS_Pending));
	};
	Add(LOCTEXT("ThisMatch", "This match"), LOCTEXT("ThisMatchTip", "Every edit of this match's host, until it ends"), true, false);
	Add(LOCTEXT("Always", "Always in this project"), FText::Format(LOCTEXT("AlwaysTip", "Every host's, with nobody asked. Kept in {0}: delete it to be asked again"), FText::FromString(AlwaysFile())), true, true);
	Add(LOCTEXT("No", "No"), LOCTEXT("NoTip", "Their edits wait, for every machine in the match, until you leave it"), false, false);
	Asking = FSlateNotificationManager::Get().AddNotification(Info);
	if (Asking)
	{
		Asking->SetCompletionState(SNotificationItem::CS_Pending);
	}
	if (const TSharedPtr<SWindow> Editor = FGlobalTabmanager::Get()->GetRootWindow()) // The one that plays may be in front of it
	{
		Editor->DrawAttention(FWindowDrawAttentionParameters());
	}
}

void FPurrEdits::Answered(bool bYes, bool bAlways)
{
	if (bAlways && !FFileHelper::SaveStringToFile(TEXT("Written by the PurrNet Cheetah plugin: what the host of a match edits runs here with nobody asked. Delete this file to be asked again.\n"), *AlwaysFile()))
	{
		UE_LOG(LogPurr, Warning, TEXT("Can't write %s, so the next match's edits are asked about again."), *AlwaysFile());
	}
	Dismiss();
	Say(bYes ? Accept : Decline);
}

void FPurrEdits::Dismiss()
{
	if (Asking)
	{
		Asking->SetCompletionState(SNotificationItem::CS_None);
		Asking->SetFadeOutDuration(0.2f);
		Asking->SetExpireDuration(0.0f);
		Asking->ExpireAndFadeout();
		Asking.Reset();
	}
}

// How an edit is going, in one line over the editor that the next takes the place of
void FPurrEdits::Note(const FString& Text)
{
	const FText Line = FText::FromString(Text.Left(1).ToUpper() + Text.Mid(1));
	if (Noted)
	{
		Noted->SetFadeOutDuration(0.0f);
		Noted->SetExpireDuration(0.0f);
		Noted->ExpireAndFadeout();
		Noted.Reset();
	}
	if (FSlateApplication::IsInitialized())
	{
		FNotificationInfo Info(Line);
		Info.ExpireDuration = 5.0f;
		Info.bUseThrobber = false;
		Noted = FSlateNotificationManager::Get().AddNotification(Info);
	}
}

void FPurrEdits::Warn(const FString& Text)
{
	Note(Text);
	UE_LOG(LogPurr, Warning, TEXT("%s"), *(Text.Left(1).ToUpper() + Text.Mid(1)));
}

#undef LOCTEXT_NAMESPACE
