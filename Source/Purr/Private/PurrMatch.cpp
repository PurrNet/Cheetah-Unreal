#include "PurrMatch.h"

#include "Engine/GameInstance.h"
#include "Engine/Console.h"
#include "Engine/Engine.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerInput.h"
#include "InputCoreTypes.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Level.h"
#include "Engine/LevelStreamingDynamic.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "LevelInstance/LevelInstanceInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "PurrBody.h"
#include "PurrGiven.h"
#include "PurrInput.h"
#include "PurrMirror.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrPackets.h"
#include "PurrResult.h"
#include "PurrSettings.h"
#include "PurrStarts.h"
#include "PurrTelemetry.h"
#include "PurrWheel.h"
#include "Serialization/MemoryReader.h"
#include "Simulated.h"

namespace
{
	const purr_unreal_api& Native()
	{
		FString Why;
		return *FPurrModule::Native(Why); // A match runs, so it was loaded
	}

	void Hear(void*, purr_unreal_weight Weight, const char* Text, uint32_t Size, const char* File, uint32_t Number)
	{
		FString Line = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Text), int32(Size));
		if (Weight == PURR_UNREAL_ERROR && Number)
		{
			const FString Place = UTF8_TO_TCHAR(File);
			if (FPurrModule::SayAt)
			{
				FPurrModule::SayAt(Line, Place, int32(Number));
				return;
			}
			Line = FString::Printf(TEXT("%s:%u: %s"), *FPaths::GetCleanFilename(Place), Number, *Line);
		}
		switch (Weight)
		{
		case PURR_UNREAL_ERROR: UE_LOG(LogPurr, Error, TEXT("%s"), *Line); break;
		case PURR_UNREAL_WARNING: UE_LOG(LogPurr, Warning, TEXT("%s"), *Line); break;
		case PURR_UNREAL_LINE: UE_LOG(LogPurr, Log, TEXT("%s"), *Line); break;
		case PURR_UNREAL_QUIET: break; // The Output Log is for what needs fixing
		}
	}

	/** What a developer calls a request by. */
	const TCHAR* Called(int32 What)
	{
		switch (What)
		{
		case PURR_UNREAL_OPEN: return TEXT("Open");
		case PURR_UNREAL_CLOSE: return TEXT("Close");
		case PURR_UNREAL_JOIN: return TEXT("Join");
		case PURR_UNREAL_CONNECT: return TEXT("ConnectTo");
		case PURR_UNREAL_KICK: return TEXT("KickPlayer");
		case PURR_UNREAL_KICK_ALL: return TEXT("KickAll");
		case PURR_UNREAL_BAN: return TEXT("BanPlayer");
		case PURR_UNREAL_UNBAN: return TEXT("UnbanPlayer");
		case PURR_UNREAL_END: return TEXT("EndMatch");
		case PURR_UNREAL_START: return TEXT("Start");
		default: return TEXT("Leave");
		}
	}

	const TCHAR* const Replaced = TEXT("Another call took its place.");

	FPurrSessionResult Failed(EPurrDisconnectReason Reason, const FString& Message)
	{
		return FPurrSessionResult{ false, Reason, Message };
	}

	FString LevelOf(const UWorld& World)
	{
		return UWorld::RemovePIEPrefix(World.GetOutermost()->GetName());
	}

	/** The level that Open Level would open by this name, by its package's. Empty where the project, or the packaged game, has none. */
	FString LevelNamed(const FString& Name)
	{
		FString Path = Name;
		if (!FPackageName::IsShortPackageName(Path))
		{
			return Path;
		}
		if (!FPlatformProperties::RequiresCookedData())
		{
			return FPackageName::SearchForPackageOnDisk(Name, &Path) ? Path : FString();
		}
		TArray<FString> Staged; // A folder for each level that has a match (StagedName)
		IFileManager::Get().FindFiles(Staged, *(UPurrMatch::StagedFolder() / TEXT("*")), false, true);
		const FString* Found = Staged.FindByPredicate([&](const FString& One) { return One.EndsWith(TEXT(".") + Name); });
		return Found ? TEXT("/") + Found->Replace(TEXT("."), TEXT("/")) : FString();
	}
}

// Whether a level has simulated Actors of its own, or a Level Instance that may hold some and that Unreal loads once it's begun
static bool Has(UWorld* World, bool& bMay)
{
	const bool bHas = bool(TActorIterator<ASimulatedActor>(World));
	for (TActorIterator<AActor> Actor(World); Actor && !bHas && !bMay; ++Actor)
	{
		const ILevelInstanceInterface* One = Cast<ILevelInstanceInterface>(*Actor);
		bMay = One && One->IsLoadingEnabled();
	}
	return bHas;
}

bool UPurrMatch::Start(const FString& Folder)
{
	if (Match && !Folder.IsEmpty() && FPaths::ConvertRelativePathToFull(Folder) != MatchFolder)
	{
		UE_LOG(LogPurr, Error, TEXT("Start can't change the build this level plays (%s) for the one in %s. Call Stop first."), *MatchFolder, *Folder);
		return false;
	}
	// A menu's waits for the level it's of
	return (Match || (Folder.IsEmpty() && IsMenu()) || Load(Folder)) && Ask(PURR_UNREAL_START);
}

// Whether this level has no match to play
bool UPurrMatch::IsMenu() const
{
	UWorld* Here = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!Here)
	{
		return false;
	}
	const FString Level = LevelOf(*Here);
	if (FPlatformProperties::RequiresCookedData())
	{
		return !FPaths::DirectoryExists(StagedFolder() / StagedName(Level));
	}
	FString Of;
	bool bMay = false;
	return !(FFileHelper::LoadFileToString(Of, *LevelFile(), FFileHelper::EHashOptions::None, FILEREAD_Silent) && Of == Level) && !Has(Here, bMay) && !bMay;
}

// The game this level plays, or the one built in Folder. It's in no match until one is started, opened or joined
bool UPurrMatch::Load(const FString& Folder)
{
	const UWorld* Here = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const FString Place = FPaths::ConvertRelativePathToFull(!Folder.IsEmpty() ? Folder
		: FPlatformProperties::RequiresCookedData() && Here ? StagedFolder() / StagedName(Here->GetOutermost()->GetName()) : FPaths::GetPath(LevelFile()));
	if (bOtherBuilt && Folder.IsEmpty() && Here)
	{
		return LoadLevel(LevelOf(*Here), *GetGameInstance()->GetWorld(), true);
	}
	FString Why;
	const purr_unreal_api* Api = FPurrModule::Native(Why);
	if (Api)
	{
		const UPurrSettings* Settings = GetDefault<UPurrSettings>();
		char Words[2048] = "";
		Match = Api->open(TCHAR_TO_UTF8(*Place), TCHAR_TO_UTF8(*Settings->ProjectKey.TrimStartAndEnd()),
			purr_unreal_hosting(Settings->HostingMode), TCHAR_TO_UTF8(*Settings->Region.TrimStartAndEnd()),
			TCHAR_TO_UTF8(FPurrStarts::OpensRoom() ? *FPurrStarts::Room() : TEXT("")), Words, sizeof Words);
		Why = UTF8_TO_TCHAR(Words);
	}
	if (!Match)
	{
		UE_LOG(LogPurr, Error, TEXT("%s"), *Why);
		return false;
	}
	Said.Reset();
	if (Packets)
	{
		Packets->Begin(Match);
	}
#if !UE_BUILD_SHIPPING
	ConsoleFolder = Place;
#endif
	Input = MakeShared<FPurrInput>(Place);
	for (const TPair<FString, TSharedPtr<FPurrGiven>>& One : Given)
	{
		One.Value->Again();
	}
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	bProfiling = false;
	ProfiledFrames.Reset();
	ProfiledNext = 0;
	Mirror = MakeShared<FPurrMirror>(World, Place);
	MatchFolder = Place;
	StartedIn = World;
	Levels = { World ? LevelOf(*World) : FString() };
	StreamsLoaded.Reset();
	LevelNumber = 0;
	LevelsOf = 0;
	ReadLevels();
	bLevelSeen = bStartHeld = false;
	Opening.Reset();
	Registering.Reset();
	// With no project there is nothing to register: any run of the editor's program has rooms, -game as well
	Native().consensus_registers(Match, bool(Register) || (WITH_EDITOR && GetDefault<UPurrSettings>()->ProjectKey.TrimStartAndEnd().IsEmpty()));
	if (KeepSeconds > 0)
	{
		KeepTicks(KeepSeconds);
	}
	SetDesyncCheck(GetDefault<UPurrSettings>()->bDesyncCheck);
	Native().correction_smoothing(Match, GetCorrectionSmoothing());
	SayLateJoin();
	bChecksJoins = !GetDefault<UPurrSettings>()->Authenticator.IsNull();
	if (bChecksJoins)
	{
		MakeAuthenticator();
		Native().authenticates(Match, true);
	}
	bEdits = Edits && Edits->Began(*this, Place);
	return true;
}

// The levels simulated code opens and streams, by the numbers the match's build has for them
void UPurrMatch::ReadLevels()
{
	const FString Was = Levels.IsValidIndex(LevelNumber) ? Levels[LevelNumber] : FString();
	TMap<FString, FStreamed> Loaded;
	for (const TPair<int32, FStreamed>& One : StreamsLoaded)
	{
		Loaded.Add(Streams[One.Key], One.Value);
	}
	Levels.SetNum(1); // The one it's built from
	Streams = { FString() };
	TArray<FString> Fields;
	FFileHelper::LoadFileToStringArray(Fields, *(MatchFolder / TEXT("game.fields")));
	for (const FString& Line : Fields)
	{
		TArray<FString> Words; // level or stream, its number, its name
		if (Line.ParseIntoArray(Words, TEXT("\t")) == 3 && Words[0] == TEXT("level") && FCString::Atoi(*Words[1]) == Levels.Num())
		{
			Levels.Add(Words[2]);
		}
		else if (Words.Num() == 3 && Words[0] == TEXT("stream") && FCString::Atoi(*Words[1]) == Streams.Num())
		{
			Streams.Add(Words[2]);
		}
	}
	// A build that came in while it plays may number them otherwise
	LevelNumber = FMath::Max(Levels.Find(Was), 0);
	StreamsLoaded.Reset();
	for (const TPair<FString, FStreamed>& One : Loaded)
	{
		if (const int32 Number = Streams.Find(One.Key); Number > 0)
		{
			StreamsLoaded.Add(Number, One.Value);
		}
		else if (ULevelStreamingDynamic* Level = One.Value.Level.Get())
		{
			Level->SetIsRequestingUnloadAndRemoval(true);
		}
	}
}

TFunction<bool(const FString&)> UPurrMatch::BuildLevel;
TFunction<void(UPurrMatch&, bool)> UPurrMatch::Starting;
IPurrEdits* UPurrMatch::Edits = nullptr;
IPurrLocalServer* UPurrMatch::LocalServer = nullptr;

bool UPurrMatch::EditsTake(const char* Line)
{
	return Native().edits_take(Match, Line);
}

void UPurrMatch::FollowEdits()
{
	while (const char* Line = bEdits && Edits && Match ? Native().edits_next(Match) : nullptr)
	{
		Edits->Told(*this, Line);
	}
}
TFunction<void(const FString&, const FString&, int32, TFunction<void(const FString&)>)> UPurrMatch::Register;

// A Consensus room takes the builds registered with its project: this one is, by the editor, while the room waits for it
void UPurrMatch::RegisterBuild()
{
	uint8 Simulation[32];
	uint32 Players = 0;
	if (!Register || !Native().consensus_unregistered(Match, Simulation, &Players))
	{
		Registering.Reset();
		return;
	}
	const FString Build = BytesToHexLower(Simulation, sizeof Simulation);
	if (Registering == Build)
	{
		return;
	}
	Registering = Build;
	Register(GetDefault<UPurrSettings>()->ProjectKey.TrimStartAndEnd(), Build, int32(Players), [Weak = TWeakObjectPtr<UPurrMatch>(this), Build](const FString& Why)
	{
		UPurrMatch* Self = Weak.Get();
		if (Self && Self->Match && Self->Registering == Build) // Else it stopped waiting meanwhile
		{
			Self->Registering.Reset();
			Native().consensus_registered(Self->Match, TCHAR_TO_UTF8(*Why));
		}
	});
}

bool UPurrMatch::MakeAuthenticator()
{
	const TSoftClassPtr<UMatchAuthenticator>& Named = GetDefault<UPurrSettings>()->Authenticator;
	UClass* Class = Named.LoadSynchronous();
	if (Class && !Class->HasAnyClassFlags(CLASS_Abstract))
	{
		Authenticator = NewObject<UMatchAuthenticator>(this, Class);
		return true;
	}
	UE_LOG(LogPurr, Error, TEXT("The authenticator %s %s, so nobody can join this game's matches. Choose another in Project Settings > Plugins > PurrNet Cheetah > Authenticator."),
		*Named.ToString(), Class ? TEXT("is abstract") : TEXT("isn't in the project"));
	return false;
}

bool UPurrMatch::CheckFor(FAnswers Answers)
{
	Checks = MoveTemp(Answers);
	return MakeAuthenticator();
}

void UPurrMatch::CheckPlayer(uint64 Id, TConstArrayView<uint8> Payload)
{
	FJoiningPlayer Player;
	Player.Id = Id;
	Authenticator->ValidateClientPayload(FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Payload.GetData()), Payload.Num()), Player);
}

// Who joins, where the project names an authenticator: what the match asks of it now.
void UPurrMatch::Authenticate()
{
	const purr_unreal_api& Api = Native();
	if (Api.proof_wanted(Match))
	{
		if (Authenticator)
		{
			Authenticator->GetClientPayload();
		}
		else
		{
			Prove(nullptr, nullptr);
		}
	}
	uint64_t Id = 0;
	const uint8_t* Proof = nullptr;
	uint32_t Size = 0;
	while (Match && Api.check_next(Match, &Id, &Proof, &Size)) // What it calls may stop the match
	{
		if (Authenticator)
		{
			CheckPlayer(Id, MakeArrayView(Proof, int32(Size)));
		}
		else
		{
			Answer(Id, FString(), nullptr);
		}
	}
}

void UPurrMatch::Prove(const FString* Payload, const FString* Message)
{
	if (!Match) // A dedicated server's check, which has no player of its own to prove
	{
		return;
	}
	if (Payload)
	{
		const FTCHARToUTF8 Bytes(**Payload, Payload->Len());
		Native().prove(Match, Bytes.Get(), uint32(Bytes.Length()));
	}
	else
	{
		Native().prove_failed(Match, Message ? TCHAR_TO_UTF8(**Message) : nullptr);
	}
}

void UPurrMatch::Answer(uint64 Player, const FString& Account, const FString* Message)
{
	if (Checks)
	{
		Checks(Player, Account, Message);
		return;
	}
	const FTCHARToUTF8 Bytes(*Account, Account.Len());
	Native().check_answer(Match, Player, Account.IsEmpty() ? nullptr : Bytes.Get(), uint32(Bytes.Length()), Message ? TCHAR_TO_UTF8(**Message) : nullptr);
}

void UPurrMatch::SetCorrectionSmoothing(float Smoothing)
{
	CorrectionSmoothing = Smoothing;
	if (Match)
	{
		Native().correction_smoothing(Match, Smoothing);
	}
}

float UPurrMatch::GetCorrectionSmoothing() const
{
	return CorrectionSmoothing.Get(GetDefault<UPurrSettings>()->CorrectionSmoothing);
}

void UPurrMatch::SetLateJoiners(EPurrLateJoiners How)
{
	LateJoiners = How;
	SayLateJoin();
}

EPurrLateJoiners UPurrMatch::GetLateJoiners() const
{
	return LateJoiners.Get(GetDefault<UPurrSettings>()->LateJoiners);
}

void UPurrMatch::SetLateJoinLimit(int32 Seconds)
{
	if (Seconds < 1 || Seconds > 3600)
	{
		UE_LOG(LogPurr, Error, TEXT("SetLateJoinLimit takes 1 to 3600 seconds, not %d. For no limit, call SetLateJoiners with AlwaysChecked."), Seconds);
		return;
	}
	if (GetLateJoiners() != EPurrLateJoiners::Checked)
	{
		UE_LOG(LogPurr, Error, TEXT("SetLateJoinLimit is only used with Late Joiners at Checked, and it's %s. Call SetLateJoiners with Checked first."), GetLateJoiners() == EPurrLateJoiners::AlwaysChecked ? TEXT("Always Checked") : TEXT("Never Checked"));
		return;
	}
	LateJoinLimit = Seconds;
	SayLateJoin();
}

int32 UPurrMatch::GetLateJoinLimit() const
{
	return LateJoinLimit.Get(FMath::Clamp(GetDefault<UPurrSettings>()->LateJoinLimit, 1, 3600));
}

void UPurrMatch::SayLateJoin()
{
	if (Match && (LateJoiners.IsSet() || LateJoinLimit.IsSet())) // Else the build's own, which has the settings
	{
		const EPurrLateJoiners How = GetLateJoiners();
		Native().late_join(Match, How == EPurrLateJoiners::Checked ? GetLateJoinLimit() : How == EPurrLateJoiners::AlwaysChecked ? -1 : -2); // As purr_embed_late_join takes it
	}
}

void UPurrMatch::SetSeparateThread(bool bOn)
{
	SeparateThread = bOn;
}

bool UPurrMatch::GetSeparateThread() const
{
	return SeparateThread.Get(GetDefault<UPurrSettings>()->bSeparateThread);
}

void UPurrMatch::SetDesyncCheck(bool bOn)
{
#if !UE_BUILD_SHIPPING
	if (Match)
	{
		Native().desync_check(Match, bOn);
	}
#endif
}

#if !UE_BUILD_SHIPPING
namespace
{
	FString ShortcutFile()
	{
		return FPaths::ProjectSavedDir() / TEXT("CheetahConsole.txt");
	}
}

void UPurrMatch::IndexShortcuts(const FString& Saved)
{
	BoundKeys.Reset();
	TArray<FString> Lines;
	Saved.ParseIntoArrayLines(Lines);
	for (const FString& Line : Lines)
	{
		const int32 Key = FCString::Atoi(*Line.Mid(1));
		if (Key >= 1 && Key <= 12) BoundKeys.AddUnique(Key - 1);
	}
}

bool UPurrMatch::ConsoleShortcuts(const APlayerController* Player, purr_unreal_input& Devices)
{
	const uint64 Was = ViewFrame;
	const UPlayerInput* Keyboard = Player ? Player->PlayerInput.Get() : nullptr;
	if (!Keyboard || Keyboard->IsPressed(EKeys::LeftShift) || Keyboard->IsPressed(EKeys::RightShift) ||
		Keyboard->IsPressed(EKeys::LeftAlt) || Keyboard->IsPressed(EKeys::RightAlt) ||
		Keyboard->IsPressed(EKeys::LeftControl) || Keyboard->IsPressed(EKeys::RightControl) ||
		Keyboard->IsPressed(EKeys::LeftCommand) || Keyboard->IsPressed(EKeys::RightCommand)) return true;
	static const FKey Keys[] = { EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F5, EKeys::F6,
		EKeys::F7, EKeys::F8, EKeys::F9, EKeys::F10, EKeys::F11, EKeys::F12 };
	const purr_unreal_api& Api = Native();
	const int32 First = Api.key("f1");
	for (const int32 Index : TArray<int32>(BoundKeys)) // A copy, as a command may stop the match
	{
		const int32 Bit = First + Index;
		if (First >= 0 && Bit < 128)
		{
			Devices.keys[Bit / 8] &= uint8(~(1u << (Bit % 8)));
			Devices.keys_pressed[Bit / 8] &= uint8(~(1u << (Bit % 8)));
		}
		if (!Keyboard->WasJustPressed(Keys[Index])) continue;
		const FString Key = FString::Printf(TEXT("F%d"), Index + 1);
		const char* Reply = Api.console(Match, TCHAR_TO_UTF8(*Key), 8);
		if (!Reply || !*Reply) continue;
		bool bSuccess = false;
		const FString Answer = *Reply == '~' ? InvokeLocal(UTF8_TO_TCHAR(Reply + 1), bSuccess) : FString(UTF8_TO_TCHAR(Reply));
		if (GEngine) GEngine->AddOnScreenDebugMessage(-1, 2.6f, FColor(130, 235, 205), Key + TEXT("   ") + Answer);
		if (ViewFrame != Was) return false; // Stop counts one
	}
	return true;
}

void UPurrMatch::RegisterConsole()
{
	RegisterLocalCommands();
	const char* Menu = Native().console(Match, "help", 0);
	if (!Menu) return;
	TArray<FString> Lines;
	FString(UTF8_TO_TCHAR(Menu)).ParseIntoArrayLines(Lines);
	FString Saved;
	if (FPaths::FileExists(ShortcutFile()) && FFileHelper::LoadFileToString(Saved, *ShortcutFile()))
	{
		Native().console(Match, TCHAR_TO_UTF8(*Saved), 10);
		IndexShortcuts(UTF8_TO_TCHAR(Native().console(Match, "", 9)));
	}
	// A shortcut can't be on a key that opens Unreal's console (Project Settings > Engine > Input > Console Keys)
	FString Openers;
	for (const FKey& Key : GetDefault<UInputSettings>()->ConsoleKeys) Openers += Key.ToString() + TEXT(" ");
	Native().console(Match, TCHAR_TO_UTF8(*Openers), 14);
	Lines.Insert(TEXT(""), 0);
	// Use Unreal's history, input focus and completion. Register each short name as well as the free-form command.
	for (const FString& Line : Lines)
	{
		int32 End = 0;
		while (End < Line.Len() && Line[End] != '(' && Line[End] != ' ') ++End;
		const FString Verb = Line.Left(End);
		const FString Name = Verb.IsEmpty() ? TEXT("cheetah") : TEXT("cheetah.") + Verb;
		if (IConsoleManager::Get().FindConsoleObject(*Name)) continue;
		auto Run = FConsoleCommandWithArgsDelegate::CreateWeakLambda(this, [this, Verb](const TArray<FString>& Args)
		{
			if (!Match) return;
			FString Request = Verb;
			TArray<FString> Words = Args;
			// Before 5.8 Unreal ends an argument at every space, one between quotes too, and leaves the quotes on
			if (Args.ContainsByPredicate([](const FString& Arg) { return Arg.StartsWith(TEXT("\"")); }))
			{
				Words.Reset();
				const FString Typed = FString::Join(Args, TEXT(" "));
				const TCHAR* At = *Typed;
				for (FString Word; FParse::Token(At, Word, false);) Words.Add(Word);
			}
			for (const FString& Arg : Words)
			{
				if (!Request.IsEmpty()) Request += TEXT(" ");
				if (Arg.IsEmpty() || Arg.Contains(TEXT(" ")) || Arg.Contains(TEXT("\"")) || Arg.Contains(TEXT("\\")))
					Request += TEXT("\"") + Arg.Replace(TEXT("\\"), TEXT("\\\\")).Replace(TEXT("\""), TEXT("\\\"")) + TEXT("\"");
				else Request += Arg;
			}
			const char* Reply = Native().console(Match, TCHAR_TO_UTF8(*Request), 6);
			if (!Reply || !*Reply) return;
			FString Answer = UTF8_TO_TCHAR(Reply + 1);
			if (*Reply == '~')
			{
				bool bSuccess = false;
				Answer = InvokeLocal(Answer, bSuccess);
				if (bSuccess && Match) Native().console(Match, TCHAR_TO_UTF8(*Request), 13);
			}
			else if (*Reply == '=')
			{
				const FString Shortcuts = UTF8_TO_TCHAR(Native().console(Match, "", 9));
				IndexShortcuts(Shortcuts);
				if (!FFileHelper::SaveStringToFile(Shortcuts, *ShortcutFile(), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
					Answer += TEXT("\nCould not save shortcuts. Check the project's Saved folder.");
			}
			UGameViewportClient* Viewport = GetGameInstance() ? GetGameInstance()->GetGameViewportClient() : nullptr;
			if (Viewport && Viewport->ViewportConsole) Viewport->ViewportConsole->OutputText(Answer);
			else UE_LOG(LogPurr, Display, TEXT("%s"), *Answer);
		});
		if (IConsoleManager::Get().RegisterConsoleCommand(*Name, Line.IsEmpty() ? TEXT("Use cheetah help for signatures.") : *Line, Run, ECVF_Cheat))
			ConsoleNames.Add(Name);
	}
}

void UPurrMatch::UnregisterConsole()
{
	for (const FString& Name : ConsoleNames) IConsoleManager::Get().UnregisterConsoleObject(*Name, false);
	ConsoleNames.Reset();
	LocalCommands.Reset();
	BoundKeys.Reset();
	ConsoleBuild = 0;
}
#endif

void UPurrMatch::Stop()
{
	++ViewFrame;
#if !UE_BUILD_SHIPPING
	UnregisterConsole();
#endif
	if (Match)
	{
		if (bEdits && Edits)
		{
			Edits->Ended(*this);
		}
		bEdits = false;
		if (Packets)
		{
			Packets->End();
		}
		Native().close(Match);
		Given.Reset(); // They may point at that match's Actors
	}
	Match = nullptr;
	bStepping = false;
	bCounted = false;
	Owed = 0;
	Opening.Reset();
	Authenticator = nullptr;
	Mirror.Reset();
	Shown.Reset();
	Under = EUnder::None;
	UnderAsk = LastAsk = 0;
	if (Server != EServer::None && LocalServer)
	{
		LocalServer->Stop();
	}
	Server = EServer::None;
	TellAwaited(TEXT("This machine's game ended first.")); // Last, as they may ask for another
}

// Everyone who awaits a call is told that it's over
void UPurrMatch::TellAwaited(const TCHAR* Why)
{
	const TArray<TPair<uint32, FPurrSessionDone>> Told = MoveTemp(Awaited);
	Awaited.Reset();
	for (const TPair<uint32, FPurrSessionDone>& One : Told)
	{
		One.Value.ExecuteIfBound(Failed(EPurrDisconnectReason::Left, Why));
	}
}

bool UPurrMatch::bOptimized = false;

FString UPurrMatch::LevelFile()
{
	return FPaths::ProjectIntermediateDir() / (bOptimized ? TEXT("PurrOptimized/level.txt") : TEXT("Purr/level.txt"));
}

FString UPurrMatch::StagedFolder()
{
	return FPaths::ProjectDir() / TEXT("Intermediate/PurrStaged"); // A Shipping game's ProjectIntermediateDir is the player's
}

FString UPurrMatch::StagedName(const FString& Level)
{
	return Level.Mid(1).Replace(TEXT("/"), TEXT("."));
}

void UPurrMatch::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Packets = MakeShared<FPurrPackets>(*this);
	FWorldDelegates::OnWorldInitializedActors.AddWeakLambda(this, [this](const FActorsInitializedParams& Ready)
	{
		if (Ready.World && Ready.World->IsGameWorld() && Ready.World->GetGameInstance() == GetGameInstance())
		{
			Begin(Ready.World);
		}
	});
	if (GEngine)
	{
		GEngine->OnTravelFailure().AddWeakLambda(this, [this](UWorld* World, ETravelFailure::Type, const FString& Why)
		{
			// Unreal has opened its default level by now where it had let the last one go, which ended the match here
			if (!Sought.IsEmpty() && Why.Contains(FPackageName::GetShortName(Sought)) && World && World->GetGameInstance() == GetGameInstance())
			{
				UE_LOG(LogPurr, Error, TEXT("Unreal couldn't open the level %s, which the match went on to. If this game is packaged, add the level to Project Settings > Packaging > List of maps to include in a packaged build, and package it again."), *Sought);
				Sought.Reset();
				Opening.Reset();
			}
		});
	}
	FWorldDelegates::LevelAddedToWorld.AddWeakLambda(this, [this](ULevel* Level, UWorld* World)
	{
		if (Mirror && Level && World && World->GetGameInstance() == GetGameInstance())
		{
			Mirror->InstanceShown(*Level);
		}
	});
}

// A level with simulated Actors has a match, which the start flags or the game's own code starts
void UPurrMatch::Begin(UWorld* World)
{
	const FString Level = LevelOf(*World);
	// The level the match opened: the match goes on, and shows its Actors here
	if (Match && !Opening.IsEmpty() && FPackageName::GetShortName(Level).Equals(FPackageName::GetShortName(Opening), ESearchCase::IgnoreCase))
	{
		bOtherBuilt = false;
		Opening.Reset();
		Sought.Reset();
		Given.Reset(); // They may point at the last level's Actors
		Shown.Reset();
		StreamsLoaded.Reset(); // Unreal let go of them with the last level, as the match did
		Mirror = MakeShared<FPurrMirror>(World, MatchFolder);
		return;
	}
	// Any other is opened by this machine's own code, which leaves the match it was in. A room it was opening is the next one's
	if (Match && StartedIn.Get() != World)
	{
		if (!Early.IsSet() && StatusNow().consensus == 1)
		{
			Early = FAsked{ PURR_UNREAL_OPEN };
			Early->Done = TakeAwaited(LastAsk);
		}
		Stop();
	}
	bool bMay = false;
	const bool bHas = Has(World, bMay);
	if (bHas || bMay)
	{
		LoadLevel(Level, *World, bHas);
		AskByFlags();
	}
}

// Loads a level's match under World, from its build: a packaged game has one for each level, and the editor builds Play's.
// False where it has none, which the Output Log explains where the level has simulated Actors (bHas)
bool UPurrMatch::LoadLevel(const FString& Level, UWorld& World, bool bHas)
{
	Stop(); // Before a build, which a match that runs would take in
	bOtherBuilt = false;
	if (FPlatformProperties::RequiresCookedData())
	{
		const FString Place = StagedFolder() / StagedName(Level);
		if (!FPaths::DirectoryExists(Place))
		{
			if (bHas)
			{
				UE_LOG(LogPurr, Error, TEXT("This game was packaged without the match of the level %s. Package it again, and look for Purr's errors in the cook's log."), *Level);
			}
			return false;
		}
		return Load(Place);
	}
	if (BuildLevel && World.IsPlayInEditor() && !BuildLevel(Level))
	{
		return false;
	}
	FString Of;
	const bool bBuilt = FFileHelper::LoadFileToString(Of, *LevelFile(), FFileHelper::EHashOptions::None, FILEREAD_Silent);
	if (Of != Level)
	{
		if (bHas && (bBuilt || !GIsEditor)) // Else its build failed, and the editor said why
		{
			UE_LOG(LogPurr, Error, TEXT("This level, %s, has no match: the editor last built %s. Open this level in the editor, press Play once, and start the game again."),
				*Level, bBuilt ? *(TEXT("the one of ") + Of) : TEXT("none"));
		}
		return false;
	}
	return Load(FString());
}

// The match the start flags have this game be in as a level opens, where its own code has asked for none
void UPurrMatch::AskByFlags()
{
	const UPurrSettings* Settings = GetDefault<UPurrSettings>();
	const bool bServes = FPurrStarts::Has(Settings->StartServerFlags), bPlays = FPurrStarts::Has(Settings->StartClientFlags);
	if (!Match || Early.IsSet() || (!bServes && !bPlays))
	{
		return;
	}
	const bool bOn = GetState() != EPurrSessionState::Offline; // Play goes on with the last one's (Starting)
	switch (Settings->HostingMode)
	{
	case EPurrHostingMode::SinglePlayer:
		if (!bOn)
		{
			Early = FAsked{ PURR_UNREAL_START };
		}
		return;
	case EPurrHostingMode::Consensus: // No player hosts: whoever is first makes the room, and to open it is to join it
		Early = FAsked{ PURR_UNREAL_OPEN };
		return;
	case EPurrHostingMode::DedicatedServer:
		if (bServes && GIsEditor && LocalServer)
		{
			RunServer(bPlays);
		}
		else if (bServes && FPurrStarts::IsServerBuild())
		{
			UE_LOG(LogPurr, Error, TEXT("This packaged server runs no match, because Hosting Mode is Dedicated Server and that server is a program of its own, without Unreal. Build it with Tools > PurrNet > Build Dedicated Server. To run matches in a packaged server instead, set Project Settings > Plugins > PurrNet Cheetah > Hosting Mode to Player Hosted."));
		}
		else if (bPlays)
		{
			Early = FAsked{ PURR_UNREAL_CONNECT, Settings->ServerAddress.TrimStartAndEnd(), Settings->ServerPort };
		}
		return;
	default:
		break;
	}
	if (bServes && !FPurrStarts::HostsHere())
	{
		if (!bPlays && !bOn)
		{
			Ask(PURR_UNREAL_START, FString(), PURR_UNREAL_UNPLAYED);
		}
		Early = FAsked{ PURR_UNREAL_OPEN };
	}
	else if (bPlays)
	{
		Early = TestRoomAsked();
	}
	else
	{
		UE_LOG(LogPurr, Warning, TEXT("Another game on this computer already runs this project's match, so this one starts none. To have it join that match, tick it in Project Settings > Plugins > PurrNet Cheetah > Start Client Flags too."));
	}
}

// Runs this level's dedicated server on this computer, and joins it
void UPurrMatch::RunServer(bool bJoins)
{
	const UPurrSettings* Settings = GetDefault<UPurrSettings>();
	const FString Address = Settings->ServerAddress.TrimStartAndEnd();
	Server = EServer::None;
	if (FPurrStarts::HostsHere(Settings->ServerPort))
	{
		UE_LOG(LogPurr, Log, TEXT("A server already runs on port %d of this computer, so this game uses that one."), Settings->ServerPort);
		if (bJoins)
		{
			Early = FAsked{ PURR_UNREAL_CONNECT, Address, Settings->ServerPort };
		}
		return;
	}
	const FString Why = LocalServer->Run(Levels[0], Settings->ServerPort, Address == TEXT("127.0.0.1") || Address == TEXT("localhost"));
	if (!Why.IsEmpty())
	{
		UE_LOG(LogPurr, Error, TEXT("The dedicated server didn't start: %s"), *Why);
		return;
	}
	Server = bJoins ? EServer::Joined : EServer::Watched;
}

void UPurrMatch::FollowServer()
{
	if (Server == EServer::None || !LocalServer)
	{
		return;
	}
	if (Server == EServer::JoinedAgain || Server == EServer::WatchedAgain) // This game took a new build, and a server of the last one isn't its any more
	{
		const bool bJoins = Server == EServer::JoinedAgain;
		LocalServer->Stop();
		RunServer(bJoins);
		UE_LOG(LogPurr, Log, TEXT("The game changed, so its dedicated server was built again and the match starts over."));
		return;
	}
	FString Why;
	const IPurrLocalServer::EState Is = LocalServer->Follow(Why);
	if (Is == IPurrLocalServer::EState::Ended)
	{
		UE_LOG(LogPurr, Error, TEXT("The dedicated server stopped: %s"), *Why);
		Server = EServer::None;
	}
	else if (Is == IPurrLocalServer::EState::Listens && Server == EServer::Joined)
	{
		Server = EServer::Watched;
		if (GetState() == EPurrSessionState::Offline && !Early.IsSet()) // Else the game's own code asked meanwhile
		{
			const UPurrSettings* Settings = GetDefault<UPurrSettings>();
			Early = FAsked{ PURR_UNREAL_CONNECT, Settings->ServerAddress.TrimStartAndEnd(), Settings->ServerPort };
		}
	}
}

// A Consensus room has no host, so whoever comes first makes it, and to open it is to join it
UPurrMatch::FAsked UPurrMatch::TestRoomAsked()
{
	if (GetDefault<UPurrSettings>()->HostingMode == EPurrHostingMode::Consensus)
	{
		return FAsked{ PURR_UNREAL_OPEN };
	}
	return FPurrStarts::HostsHere() ? FAsked{ PURR_UNREAL_CONNECT, TEXT("127.0.0.1"), FPurrStarts::Port } : FAsked{ PURR_UNREAL_JOIN, FPurrStarts::Room() };
}

bool UPurrMatch::HasTestRoom()
{
	return FPurrStarts::Meets();
}

bool UPurrMatch::JoinTestRoom()
{
	return Ask(TestRoomAsked());
}

void UPurrMatch::Deinitialize()
{
	FWorldDelegates::OnWorldInitializedActors.RemoveAll(this);
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	if (GEngine)
	{
		GEngine->OnTravelFailure().RemoveAll(this);
	}
	Awaited.Reset(); // The game is over: nobody who waits is told
	Early.Reset();
	Stop();
	Super::Deinitialize();
}

// Whether a level that this machine's own code opened is on its way
bool UPurrMatch::IsTravelling() const
{
	const UGameInstance* Game = GetGameInstance();
	const FWorldContext* Context = Game ? Game->GetWorldContext() : nullptr;
	return Opening.IsEmpty() && Context && (!Context->TravelURL.IsEmpty() || (Context->World() && Context->World()->IsInSeamlessTravel()));
}

// An Open or a Join in a menu waits for the level the menu opens, and nothing else would say that none comes
void UPurrMatch::WaitEarly(float DeltaSeconds)
{
	constexpr float Seconds = 5.0f;
	if (!Early.IsSet() || Early->Waited > Seconds)
	{
		return;
	}
	Early->Waited = IsTravelling() ? 0.0f : Early->Waited + FMath::Min(DeltaSeconds, 0.25f);
	if (Early->Waited > Seconds && Early->Done.IsBound())
	{
		const FAsked Asked = MoveTemp(*Early);
		Early.Reset();
		Asked.Done.Execute(Failed(EPurrDisconnectReason::Failed,
			FString::Printf(TEXT("%s: this level has no simulated Actors, so it has no match. Set Level to the level to play."), Called(Asked.What))));
	}
	else if (Early->Waited > Seconds)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s is waiting for a match, and this level runs none. Open a level that has simulated Actors with Open Level, or call Leave to stop waiting."), Called(Early->What));
	}
}

// A match about to start on this machine begins where this one is: in the level the match went on to, with those it streamed
void UPurrMatch::SayOpening(const purr_unreal_api& Api)
{
	const auto Say = [&](const char* Name, int32 Number)
	{
		const purr_unreal_value Value{ PURR_UNREAL_PLAIN, &Number, sizeof Number, 1, nullptr };
		char Why[512] = "";
		if (!Api.opening(Match, Name, &Value, 1, Why, sizeof Why))
		{
			UE_LOG(LogPurr, Error, TEXT("The new match can't begin in this level, and begins in the one it was built from: %s"), UTF8_TO_TCHAR(Why));
		}
	};
	bStartHeld = false;
	if (LevelNumber > 0)
	{
		Say("Unreal.Levels.Begin", LevelNumber);
	}
	for (const TPair<int32, FStreamed>& One : StreamsLoaded)
	{
		Say("Unreal.Streams.Begin", One.Key);
	}
}

void UPurrMatch::Advance(float DeltaSeconds)
{
	if (!Match)
	{
		WaitEarly(DeltaSeconds);
		return;
	}
	Owed += DeltaSeconds;
	if (bStepping)
	{
		constexpr float BehindMost = 0.1f; // Seconds: a match farther behind is waited for
		const purr_unreal_ready Ready = Native().frame_ready(Match, !GetSeparateThread() || Owed > BehindMost);
		if (Ready == PURR_UNREAL_RUNNING)
		{
			const APlayerController* Player = InputOf.Get();
			if (!Player && GetGameInstance())
			{
				Player = GetGameInstance()->GetFirstLocalPlayerController();
			}
			bool bDevices = true;
#if !UE_BUILD_SHIPPING
			const UGameViewportClient* Client = GetGameInstance() ? GetGameInstance()->GetGameViewportClient() : nullptr;
			bDevices = !Client || !Client->ViewportConsole || !Client->ViewportConsole->ConsoleActive();
#endif
			Input->Miss(Player, GetTickableGameObjectWorld(), bDevices);
			return;
		}
		bStepping = false;
		++ViewFrame;
		ShowFrame(Ready == PURR_UNREAL_SHOWN, 0);
		if (!Match) // A handler stopped it
		{
			return;
		}
	}
	FollowServer();
	if (Early.IsSet() && !IsTravelling()) // With this level's match, before its first frame
	{
		const FAsked Asked = MoveTemp(*Early);
		Early.Reset();
		Ask(Asked);
		if (!Match) // Who asked was told that it can't be, and stopped it
		{
			return;
		}
	}
	FVector2D Screen(1280, 720);
	if (const UGameViewportClient* Viewport = GetGameInstance() ? GetGameInstance()->GetGameViewportClient() : nullptr)
	{
		Viewport->GetViewportSize(Screen);
	}
	const purr_unreal_api& Api = Native();
	const APlayerController* Player = InputOf.Get();
	if (!Player && GetGameInstance())
	{
		Player = GetGameInstance()->GetFirstLocalPlayerController();
	}
	purr_unreal_input Devices{};
	Input->ReadScreen(Api, Match, Player, Screen);
#if !UE_BUILD_SHIPPING
	const UGameViewportClient* Client = GetGameInstance() ? GetGameInstance()->GetGameViewportClient() : nullptr;
	if (!Client || !Client->ViewportConsole || !Client->ViewportConsole->ConsoleActive())
#endif
	{
		Input->Read(Player, Devices);
#if !UE_BUILD_SHIPPING
		if (!BoundKeys.IsEmpty() && !ConsoleShortcuts(Player, Devices)) return; // Another match's frames are the next ones
#endif
		Input->ReadActions(Api, Match, Player, GetTickableGameObjectWorld());
	}
	for (const TPair<FString, TSharedPtr<FPurrGiven>>& One : Given)
	{
		One.Value->Renew(Api, Match);
	}
	if (Results)
	{
		Results->Check();
	}
	++ViewFrame;
	if (bStartHeld)
	{
		ReadLevels(); // A build that couldn't go on with the last one's match
		SayOpening(Api);
	}
	if (bProfiling != bProfiled)
	{
		bProfiling = bProfiled;
		Api.profile(Match, bProfiling);
	}
	const bool bTimed = bProfiling; // No clock is read otherwise
	const double Began = bTimed ? FPlatformTime::Seconds() : 0;
	const float Seconds = Owed;
	Owed = 0;
	if (GetSeparateThread() && Api.frame_begin(Match, Seconds, float(Screen.X), float(Screen.Y), &Devices))
	{
		bStepping = true;
		Input->Begun();
		return;
	}
	const bool bRead = Api.frame(Match, Seconds, float(Screen.X), float(Screen.Y), &Devices);
	ShowFrame(bRead, Began);
}

void UPurrMatch::ShowFrame(bool bRead, double Began)
{
	const purr_unreal_api& Api = Native();
	const bool bTimed = bProfiled && Began > 0; // One on its own thread takes none of this one's
	const double Shows = bTimed ? FPlatformTime::Seconds() : 0;
#if !UE_BUILD_SHIPPING
	// A live edit can add, rename or remove commands. Keep Unreal's completion list in sync.
	if (const uint64 CurrentBuild = Api.build(Match); CurrentBuild && CurrentBuild != ConsoleBuild)
	{
		UnregisterConsole();
		ConsoleBuild = CurrentBuild;
		RegisterConsole();
	}
#endif
	Input->Sent(StatusNow().predicted_tick);
	Api.log(Match, Hear, this);
	const FString Problem = bRead ? FString() : FString(UTF8_TO_TCHAR(Api.last_error(Match)));
	if (!Problem.IsEmpty() && Problem != Said)
	{
		UE_LOG(LogPurr, Error, TEXT("The match can't be shown: %s. Build the game again."), *Problem);
	}
	Said = Problem;

	for (auto It = Shown.CreateIterator(); It; ++It)
	{
		FShown& Its = It->Value;
		AActor* Actor = Its.Actor.Get();
		const uint32 Row = RowOf(It->Key);
		if (!Actor || Row == PURR_UNREAL_NONE)
		{
			It.RemoveCurrent();
			continue;
		}
		FTransform Place;
		if (PlaceOfRow(Row, Place) && !(Its.bPlaced && Place.Equals(Its.Place, 0.0)))
		{
			Its.Place = Place;
			Its.bPlaced = true;
			Actor->SetActorTransform(Place, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	// While a level opens, its Actors wait for it, as they do under a menu
	if (const TSharedPtr<FPurrMirror> Its = Mirror; Under != EUnder::Asks && !FollowLevel(Api)) // What its Actors do may stop the match
	{
		FollowStreams(Api); // ...and a streamed level's wait for it
		Its->Update(Api, Match, [this](uint32 Row, FTransform& Place) { return PlaceOfRow(Row, Place); });
#if WITH_EDITOR
		for (int32 i = Inspected.Num() - 1; Match && i >= 0; i--)
		{
			if (UActorComponent* Part = Inspected[i].Get())
			{
				Its->ShowSettings(Api, Match, *Part);
			}
			else
			{
				Inspected.RemoveAtSwap(i);
			}
		}
#endif
	}
	if (bTimed)
	{
		constexpr int32 Kept = 256;
		ProfiledFrames.SetNumZeroed(FMath::Min(ProfiledFrames.Num() + 1, Kept));
		ProfiledFrames[ProfiledNext] = FVector2D(Shows - Began, FPlatformTime::Seconds() - Shows) * 1000;
		ProfiledNext = (ProfiledNext + 1) % Kept;
	}

	if (Match)
	{
		RegisterBuild();
		FollowEdits();
	}

	// Last, as a handler may stop the match or ask for another
	bStartHeld = Match && StatusNow().start_held;
	HearSession(Api);
	if (Match && bChecksJoins)
	{
		Authenticate();
	}
	if (const TSharedPtr<FPurrPackets> Its = Packets) // After who is there was told
	{
		Its->Frame();
	}
}

bool UPurrMatch::SendPacketOf(const UScriptStruct& Struct, const void* Packet, const TConstArrayView<FPlayerID>* Players)
{
	return Packets && Packets->Send(Struct, Packet, Players);
}

void UPurrMatch::HearPackets(const UScriptStruct& Struct, const TSharedRef<Purr::FPacketHearer>& Hearer)
{
	if (Packets)
	{
		Packets->Hear(Struct, Hearer);
	}
}

void UPurrMatch::ForgetPackets(const UScriptStruct& Struct, const UObject* Object, const ANSICHAR* Kind, const void* Method)
{
	if (Packets)
	{
		Packets->Forget(Struct, Object, Kind, Method);
	}
}

void UPurrMatch::PointAt(const FProperty& Property, void* To, const FPurrEntity& Entity) const
{
	if (Mirror)
	{
		Mirror->PointAt(Property, To, Entity);
	}
}

// What became of the session since the last frame
void UPurrMatch::HearSession(const purr_unreal_api& Api)
{
	purr_unreal_session Told;
	while (Match && Api.session_next(Match, &Told))
	{
		const EPurrDisconnectReason Reason = EPurrDisconnectReason(Told.number);
		const FString Text = UTF8_TO_TCHAR(Told.text);
		switch (Told.kind)
		{
		case PURR_UNREAL_CONNECTED:
			CountMatch();
			OnConnected.Broadcast();
			break;
		case PURR_UNREAL_DISCONNECTED:
			bCounted &= Told.ok != 0; // An open was refused, and the match goes on with who is in it
			OnDisconnected.Broadcast(Reason, Text);
			break;
		case PURR_UNREAL_ROOM:
			CountMatch();
			OnRoomChanged.Broadcast(Text);
			break;
		case PURR_UNREAL_JOINED:
			CountMatch();
			OnPlayerJoined.Broadcast(FPlayerID{ int32(Told.number) });
			break;
		case PURR_UNREAL_LEFT: OnPlayerLeft.Broadcast(FPlayerID{ int32(Told.number) }); break;
		case PURR_UNREAL_HOST: OnHostChanged.Broadcast(Told.number != 0); break;
		case PURR_UNREAL_ASKED:
			const FPurrSessionDone Done = TakeAwaited(Told.request);
			if (Told.request == UnderAsk)
			{
				UnderAsk = 0;
				Under = Told.ok ? EUnder::Enters : EUnder::None;
				if (!Told.ok)
				{
					Stop(); // The menu stays, with no match again
				}
			}
			Done.ExecuteIfBound(FPurrSessionResult{ Told.ok != 0, Reason, Text, UTF8_TO_TCHAR(Told.room) });
			break;
		}
	}
}

// Tells the telemetry of a match once, from when it has a room or others in it
void UPurrMatch::CountMatch()
{
	if (bCounted)
	{
		return;
	}
	const purr_unreal_status Now = StatusNow();
	const int32 Players = GetPlayers().Num();
	const FString Transport = FPurrTelemetry::TransportOf(int32(Now.consensus), Now.server != 0, Players, UTF8_TO_TCHAR(Now.room));
	if (!Transport.IsEmpty())
	{
		bCounted = true;
		FPurrTelemetry::Connection(Transport, Players);
	}
}

// Who awaits that request, and does so no more
FPurrSessionDone UPurrMatch::TakeAwaited(uint32 Request)
{
	const int32 At = Awaited.IndexOfByPredicate([Request](const TPair<uint32, FPurrSessionDone>& One) { return One.Key == Request; });
	if (At == INDEX_NONE)
	{
		return FPurrSessionDone();
	}
	const FPurrSessionDone Done = Awaited[At].Value;
	Awaited.RemoveAt(At);
	return Done;
}

// Opens the level of the scene the match shows, where Unreal has another, and says whether one is on its way. A scene of
// the match that is a level says which by UnrealLevel, which OpenLevel's lowering adds
bool UPurrMatch::FollowLevel(const purr_unreal_api& Api)
{
	if (Under == EUnder::Enters) // Joined from a menu: the match's level takes its place, which may be another by now
	{
		Under = EUnder::None;
		if (!FollowLevel(Api))
		{
			LevelNumber = 0;
			Opening = Sought = Levels[0];
			UGameplayStatics::OpenLevel(GetTickableGameObjectWorld(), FName(*Opening));
		}
		return true;
	}
	if (const uint64 Now = Api.build(Match); Now && Now != LevelsOf)
	{
		if (LevelsOf)
		{
			ReadLevels();
			if (Server != EServer::None)
			{
				Server = Server == EServer::Joined || GetState() != EPurrSessionState::Offline ? EServer::JoinedAgain : EServer::WatchedAgain;
				Ask(PURR_UNREAL_LEAVE);
			}
		}
		LevelsOf = Now;
		bOpensLevels = Api.type(Match, "UnrealLevel") != 0; // Also where it opens none but its own again
	}
	const uint32 Type = bOpensLevels ? Api.type(Match, "UnrealLevel") : 0;
	purr_unreal_rows Section;
	purr_unreal_field Which;
	purr_unreal_entity Entity;
	uint32 Row = 0;
	int32 Level = 0;
	if (!Type || !Api.rows(Match, Type, &Section) || Section.count != 1 || !Api.field(Match, Type, "which", &Which)
		|| Which.size != sizeof Level || Which.offset + sizeof Level > Section.stride)
	{
		return !Opening.IsEmpty();
	}
	FMemory::Memcpy(&Row, Section.rows, sizeof Row);
	FMemory::Memcpy(&Level, Section.values + Which.offset, sizeof Level);
	if (!Api.entity(Match, Row, &Entity))
	{
		return !Opening.IsEmpty();
	}
	const FPurrEntity Key{ Entity.birth, Entity.lineage };
	const uint16 Its = StatusNow().match;
	const bool bAnother = !bLevelSeen || Its != LevelMatch;
	LevelMatch = Its;
	if ((bLevelSeen && Key == LevelShown && Level == LevelNumber) || !Levels.IsValidIndex(Level))
	{
		return !Opening.IsEmpty();
	}
	bLevelSeen = true;
	LevelShown = Key;
	if (bAnother && Level == LevelNumber && Opening.IsEmpty()) // Another match, that begins in the level Unreal has
	{
		Mirror->Again();
		return false;
	}
	LevelNumber = Level;
	Opening = Sought = Levels[Level];
	UGameplayStatics::OpenLevel(GetTickableGameObjectWorld(), FName(*Opening));
	return true;
}

// Loads beside the level each level the match shows streamed, as LoadStreamLevel would, and lets go of each it no longer
// shows. A streamed level's scene says which it is by UnrealStream, which LoadStreamLevel's lowering adds; its Actors are
// the mirror's once Unreal shows it, and wait until then
void UPurrMatch::FollowStreams(const purr_unreal_api& Api)
{
	const uint32 Type = Streams.Num() > 1 ? Api.type(Match, "UnrealStream") : 0;
	if (!Type)
	{
		return;
	}
	const purr_unreal_status Now = StatusNow();
	if (!Now.in_match && (Now.start_held || Now.consensus == 1 || EPurrSessionState(Now.state) == EPurrSessionState::Connecting))
	{
		return; // Another match is on its way, and those it has too stay
	}
	TMap<int32, FPurrEntity> Wanted; // By their numbers, the scene of each
	purr_unreal_rows Section;
	purr_unreal_field Which;
	if (Api.rows(Match, Type, &Section) && Section.values && Api.field(Match, Type, "which", &Which) && Which.size == sizeof(int32)
		&& Which.offset + sizeof(int32) <= Section.stride)
	{
		for (uint32 k = 0; k < Section.count; k++)
		{
			int32 Number = 0;
			uint32 Row = 0;
			purr_unreal_entity Entity = {};
			FMemory::Memcpy(&Number, Section.values + SIZE_T(k) * Section.stride + Which.offset, sizeof Number);
			FMemory::Memcpy(&Row, Section.rows + SIZE_T(k) * sizeof Row, sizeof Row);
			if (Streams.IsValidIndex(Number) && Number > 0 && Api.entity(Match, Row, &Entity))
			{
				Wanted.Add(Number, { Entity.birth, Entity.lineage });
			}
		}
	}
	for (auto It = StreamsLoaded.CreateIterator(); It; ++It)
	{
		if (!Wanted.Contains(It->Key))
		{
			if (ULevelStreamingDynamic* Level = It->Value.Level.Get())
			{
				Level->SetIsRequestingUnloadAndRemoval(true);
			}
			Mirror->StreamGone(It->Key);
			It.RemoveCurrent();
		}
	}
	UWorld* World = GetTickableGameObjectWorld();
	for (const TPair<int32, FPurrEntity>& One : Wanted)
	{
		const int32 Number = One.Key;
		FStreamed& Its = StreamsLoaded.FindOrAdd(Number);
		if (!Its.Level.IsValid() && !Its.bMissing && World)
		{
			FString Path = Streams[Number];
			if (FPackageName::IsShortPackageName(Path) && !FPackageName::SearchForPackageOnDisk(Path, &Path))
			{
				Its.bMissing = true;
				UE_LOG(LogPurr, Error, TEXT("Can't stream the level %s: the project has no level of that name. Name a level the Content Browser has, as \"Rooms\" or \"/Game/Maps/Rooms\"."), *Streams[Number]);
				continue;
			}
			bool bLoads = false;
			Its.Level = ULevelStreamingDynamic::LoadLevelInstance(World, Path, FVector::ZeroVector, FRotator::ZeroRotator, bLoads);
			Its.bShown = false;
		}
		const ULevel* Loaded = Its.Level.IsValid() ? Its.Level->GetLoadedLevel() : nullptr;
		if (!Its.bShown && Loaded && Loaded->bIsVisible)
		{
			Mirror->StreamShown(Number, *Loaded);
			Its.bShown = true;
		}
		else if (Its.bShown && Loaded && !(One.Value == Its.Scene)) // Another match's, or the match let go of it and loaded it again at once
		{
			Mirror->StreamAgain(Api, Match, Number, *Loaded);
		}
		Its.Scene = One.Value;
	}
}

float UPurrMatch::KeepSeconds = 0;
bool UPurrMatch::bProfiled = false;

// purr/embed.h lays it out, by purr_embed_profile_window
bool UPurrMatch::ReadProfile(float Seconds, FPurrProfile& Out) const
{
	uint32 Size = 0, Version = 0, Number = 0, State = 0, Count = 0;
	const uint8* Bytes = Match ? Native().profile_window(Match, Seconds, &Size) : nullptr;
	if (!Bytes)
	{
		return false;
	}
	FMemoryReaderView Ar(TConstArrayView<uint8>(Bytes, int32(Size)));
	Ar << Version << Number;
	if (Version != 1 || Number == Out.Number)
	{
		return false;
	}
	const auto Text = [&Ar, Bytes]
	{
		uint16 Letters = 0;
		Ar << Letters;
		const int64 At = Ar.Tell();
		if (Ar.IsError() || At + Letters > Ar.TotalSize())
		{
			Ar.SetError();
			return FString();
		}
		Ar.Seek(At + Letters);
		return FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Bytes + At), Letters);
	};
	Out = FPurrProfile();
	Out.Number = Number;
	uint32 Counts[4]; // Ticks, those run again, rollbacks, frames: the sentences have them
	double Times[5];  // The span's seconds, and what its systems, the rest, the ticks run again and the rollbacks took
	Ar << State << Counts[0] << Counts[1] << Counts[2] << Counts[3] << Times[0] << Times[1] << Times[2] << Times[3] << Times[4];
	Out.bPaused = State == 1;
	Out.Summary = FText::FromString(Text());
	Out.Cost = FText::FromString(Text());
	Out.Highest = FText::FromString(Text());
	Ar << Count;
	for (uint32 i = 0; i < Count && !Ar.IsError(); i++)
	{
		Ar << Out.Bars.AddZeroed_GetRef();
	}
	for (TArray<FPurrProfileRow>* Rows : { &Out.Systems, &Out.Views })
	{
		Ar << Count;
		for (uint32 i = 0; i < Count && !Ar.IsError(); i++)
		{
			FPurrProfileRow& Row = Rows->AddDefaulted_GetRef();
			double Ms = 0; // As its first column says it
			Ar << Ms << Row.Share << Row.Line << Row.Column;
			Row.Name = Text();
			Row.File = Text();
			for (FText& Column : Row.Columns)
			{
				Column = FText::FromString(Text());
			}
		}
	}
	if (Ar.IsError())
	{
		Out = FPurrProfile();
	}
	return true;
}

void UPurrMatch::ClearProfile()
{
	if (Match)
	{
		Native().profile_clear(Match);
	}
}

FVector2D UPurrMatch::ProfiledFrame() const
{
	FVector2D All = FVector2D::ZeroVector;
	for (const FVector2D& One : ProfiledFrames)
	{
		All += One;
	}
	return All / FMath::Max(ProfiledFrames.Num(), 1);
}

void UPurrMatch::KeepTicks(float Seconds)
{
	if (Match)
	{
		Native().keep(Match, Seconds);
	}
}

FPurrTravel UPurrMatch::GetTravel() const
{
	FPurrTravel Out;
	if (!Match)
	{
		return Out;
	}
	purr_unreal_travel Is;
	Native().travel(Match, &Is);
	Out.State = FPurrTravel::EState(Is.state);
	Out.First = int32(Is.first);
	Out.Kept = int32(Is.kept);
	Out.Last = int32(Is.last);
	Out.Shown = int32(Is.shown);
	Out.TickRate = int32(Is.tick_rate);
	Out.Checked = int32(Is.checked);
	Out.Differs = int32(Is.differs);
	Out.Unreadable = int32(Is.unreadable);
	Out.bPlaying = Is.playing != 0;
	Out.bBackground = Is.background != 0;
	Out.OtherBuild = Is.other_build;
	Out.Followed = Is.followed;
	Out.Can = uint8(Is.can);
	Out.Hash = Is.hash;
	Out.Got = Is.got;
	Out.Expected = Is.expected;
	Out.Why = UTF8_TO_TCHAR(Is.why);
	Out.Refused = UTF8_TO_TCHAR(Is.refused);
	return Out;
}

FString UPurrMatch::Words(EPurrWords Of) const
{
	return Match ? FString(UTF8_TO_TCHAR(Native().words(Match, purr_unreal_words(Of)))) : FString();
}

bool UPurrMatch::SetPaused(bool bPaused)
{
	return Match && Native().pause(Match, bPaused);
}

bool UPurrMatch::StepTick()
{
	return Match && Native().step(Match);
}

bool UPurrMatch::ShowTick(int32 Tick)
{
	return Match && Native().show(Match, uint32(FMath::Max(Tick, 0)));
}

bool UPurrMatch::ContinueFromHere()
{
	return Match && Native().go_on(Match) && SetPaused(false);
}

bool UPurrMatch::SaveRecording(const FString& File)
{
	uint32 Size = 0;
	const uint8* Bytes = Match ? Native().recording(Match, &Size) : nullptr;
	return Bytes && FFileHelper::SaveArrayToFile(TConstArrayView<uint8>(Bytes, int32(Size)), *File);
}

bool UPurrMatch::Replay(const FString& File, FString& Why)
{
	TArray<uint8> Bytes;
	if (!Match)
	{
		Why = TEXT("No match is running.");
		return false;
	}
	if (!FFileHelper::LoadFileToArray(Bytes, *File, FILEREAD_Silent))
	{
		Why = FString::Printf(TEXT("Can't read %s. Choose a .purrrec file."), *File);
		return false;
	}
	if (Native().replay(Match, Bytes.GetData(), uint32(Bytes.Num())))
	{
		return true;
	}
	Why = Words(EPurrWords::TravelNote);
	return false;
}

void UPurrMatch::EndReplay()
{
	if (Match)
	{
		Native().replay_end(Match);
	}
}

bool UPurrMatch::SaveCheckpoint(TArray<uint8>& Bytes, FString& Message)
{
	Bytes.Reset();
	Message = TEXT("No match is running.");
	if (!Match)
	{
		return false;
	}
	purr_unreal_checkpoint Is;
	uint32 Size = 0;
	const uint8* Saved = Native().checkpoint_save(Match, &Size, &Is);
	Message = UTF8_TO_TCHAR(Is.said);
	if (Saved)
	{
		Bytes.Append(Saved, int32(Size));
	}
	return Saved != nullptr;
}

bool UPurrMatch::LoadCheckpoint(const TArray<uint8>& Bytes, FString& Message)
{
	FString Lost;
	return LoadCheckpoint(Bytes, Message, Lost);
}

bool UPurrMatch::LoadCheckpoint(const TArray<uint8>& Bytes, FString& Message, FString& Lost)
{
	Message = TEXT("No match is running.");
	if (!Match)
	{
		return false;
	}
	purr_unreal_checkpoint Is;
	const bool bLoaded = Native().checkpoint_load(Match, Bytes.GetData(), uint32(Bytes.Num()), &Is);
	Message = UTF8_TO_TCHAR(Is.said);
	Lost = UTF8_TO_TCHAR(Is.lost);
	return bLoaded;
}

#if WITH_EDITOR
static bool HasSettings(const UActorComponent* Part)
{
	return Part && (Part->IsA<UPurrBodyComponent>() || Part->IsA<UPurrWheelComponent>());
}
#endif

bool UPurrMatch::Change(UObject& Of, const FProperty& Property, FString& Why)
{
	const bool bTaken = Match && Mirror && Mirror->Give(Native(), Match, Of, Property, [this](uint32 Type, uint32 Offset, const FPurrEntity& Entity, TConstArrayView<uint8> Value)
	{
		return Native().change(Match, Type, Offset, Entity.Birth, Entity.Lineage, Value.GetData(), uint32(Value.Num()));
	}, Why);
#if WITH_EDITOR
	// One that's refused is put back, and what's taken is shown with the next frame
	if (UActorComponent* Part = Cast<UActorComponent>(&Of); HasSettings(Part) && Match && Mirror)
	{
		Inspected.AddUnique(Part);
		if (!bTaken)
		{
			Mirror->ShowSettings(Native(), Match, *Part);
		}
	}
#endif
	return bTaken;
}

#if WITH_EDITOR

void UPurrMatch::Inspect(AActor& Actor)
{
	for (UActorComponent* Part : Actor.GetComponents())
	{
		if (Match && Mirror && HasSettings(Part))
		{
			Inspected.AddUnique(Part);
			Mirror->ShowSettings(Native(), Match, *Part);
		}
	}
}

FString UPurrMatch::WhyFixed() const
{
	return Match ? FString(UTF8_TO_TCHAR(Native().fixed(Match))) : FString(TEXT("no match runs."));
}

bool UPurrMatch::CanEdit(const UObject& Of, const FProperty& Property) const
{
	return !Match || !Mirror || Mirror->CanEdit(Of, Property, WhyFixed().IsEmpty());
}

#endif

bool UPurrMatch::PlaceOfRow(uint32 Row, FTransform& OutPlace) const
{
	const purr_unreal_api& Api = Native();
	OutPlace = FTransform::Identity;
	// A parent comes before its children or after, so the chain is walked up, as far as there are entities
	for (uint32 Left = Api.entity_count(Match); Row != PURR_UNREAL_NONE && Left > 0; Left--)
	{
		purr_unreal_place Own;
		if (!Api.place(Match, Row, &Own))
		{
			return false;
		}
		OutPlace = OutPlace * FTransform(FQuat(Own.rotation[0], Own.rotation[1], Own.rotation[2], Own.rotation[3]),
			FVector(Own.position[0], Own.position[1], Own.position[2]), FVector(Own.scale[0], Own.scale[1], Own.scale[2]));
		Row = Own.parent;
	}
	return true;
}

uint32 UPurrMatch::RowOf(const FPurrEntity& Entity) const
{
	return Match ? Native().find(Match, Entity.Birth, Entity.Lineage) : PURR_UNREAL_NONE;
}

bool UPurrMatch::GetPlace(const FPurrEntity& Entity, FTransform& OutPlace) const
{
	const uint32 Row = RowOf(Entity);
	return Row != PURR_UNREAL_NONE && PlaceOfRow(Row, OutPlace);
}

bool UPurrMatch::ReadBytes(const FPurrEntity& Entity, const ANSICHAR* Component, const ANSICHAR* Field, void* Out, uint32 Size) const
{
	const uint32 Row = RowOf(Entity);
	return Row != PURR_UNREAL_NONE && Native().read(Match, Row, Component, Field, Out, Size);
}

bool UPurrMatch::ColumnBytes(const ANSICHAR* Component, const ANSICHAR* Field, uint32 Size, const uint8*& Data, int32& Count, uint32& Stride) const
{
	purr_unreal_rows Column{};
	if (!Match || !purr_unreal_column(&Native(), Match, Component, Field, Size, &Column)) return false;
	Data = Column.values;
	Count = int32(Column.count);
	Stride = Column.stride;
	return true;
}

int32 UPurrMatch::CopyField(const UClass& Class, const UClass* Component, FName Field, const FArrayProperty& Into, void* To, FString& Why) const
{
	if (!Match || !Mirror)
	{
		FScriptArrayHelper(&Into, To).EmptyValues();
		return 0;
	}
	return Mirror->CopyAll(Native(), Match, Class, Component, Field, Into, To, [this](uint32 Row, FTransform& Place) { return PlaceOfRow(Row, Place); }, Why);
}

TArray<FPurrEntity> UPurrMatch::FindAll(const ANSICHAR* Component) const
{
	TArray<FPurrEntity> Found;
	if (!Match || !Component) return Found;
	const purr_unreal_api& Api = Native();
	purr_unreal_rows Section;
	if (!Api.rows(Match, Api.type(Match, Component), &Section)) return Found;
	Found.Reserve(int32(Section.count));
	// Most sections are in entity order. Keep FindAll's packet order even for unordered sections.
	TArray<uint32> Ordered;
	uint32 Previous = 0;
	for (uint32 I = 0; I < Section.count; ++I)
	{
		uint32 Row;
		FMemory::Memcpy(&Row, Section.rows + SIZE_T(I) * sizeof Row, sizeof Row);
		if (I && Row <= Previous)
		{
			Ordered.SetNumUninitialized(int32(Section.count));
			FMemory::Memcpy(Ordered.GetData(), Section.rows, SIZE_T(Section.count) * sizeof Row);
			Ordered.Sort();
			break;
		}
		Previous = Row;
	}
	for (uint32 I = 0; I < Section.count; ++I)
	{
		uint32 Row;
		if (Ordered.IsEmpty()) FMemory::Memcpy(&Row, Section.rows + SIZE_T(I) * sizeof Row, sizeof Row);
		else if (I && Ordered[I] == Ordered[I - 1]) continue;
		else Row = Ordered[I];
		purr_unreal_entity At;
		if (Api.entity(Match, Row, &At) && !At.local) Found.Add(FPurrEntity{ At.birth, At.lineage });
	}
	return Found;
}

bool UPurrMatch::CopyResult(const UScriptStruct& Struct, void* Into, FString& Why) const
{
	const FStructOnScope Starts(&Struct);
	Struct.CopyScriptStruct(Into, Starts.GetStructMemory());
	return Match && Mirror && Mirror->CopyResult(Native(), Match, Struct, Into, Why);
}

void* UPurrMatch::Result(const UScriptStruct& Struct)
{
	if (!Results)
	{
		Results = MakeShared<FPurrResult>();
	}
	return Results->Get(this, Struct, ViewFrame);
}

bool UPurrMatch::SetInput(const UScriptStruct& Struct, const void* Value)
{
	const FString Called = Purr::CodeName(Struct);
	TSharedPtr<FPurrGiven>& One = Given.FindOrAdd(Called);
	if (!One)
	{
		One = MakeShared<FPurrGiven>();
	}
	return One->Set(Struct, Called, Value) && (!Match || One->Give(Native(), Match, false));
}

bool UPurrMatch::Command(const FPurrEntity& Entity, const FString& Name, TConstArrayView<Purr::FArgument> Arguments, FString& Why)
{
	if (!Match)
	{
		Why = TEXT("no match is running.");
		return false;
	}
	TArray<purr_unreal_value, TInlineAllocator<8>> Values;
	FPurrParts Parts;
	for (const Purr::FArgument& One : Arguments)
	{
		Values.Add(Parts.Of(One));
	}
	char Words[512] = "";
	const bool bSent = Native().command(Match, TCHAR_TO_UTF8(*Name), Entity.Birth, Entity.Lineage, Values.GetData(), uint32(Values.Num()), Words, sizeof Words);
	Why = UTF8_TO_TCHAR(Words);
	return bSent;
}

ASimulatedActor* UPurrMatch::GetActor(const FPurrEntity& Entity) const
{
	return Mirror ? Mirror->Find(Entity) : nullptr;
}

FPurrEntity UPurrMatch::GetEntityOf(const AActor* Actor) const
{
	return Mirror && Actor ? Mirror->EntityOf(*Actor) : FPurrEntity{};
}

ASimulatedActor* UPurrMatch::GetActorWith(const FPurrEntity& Entity) const
{
	if (ASimulatedActor* Is = GetActor(Entity))
	{
		return Is;
	}
	uint64 Of[2];
	return Read(Entity, "Box3D.Part", "of", Of) ? GetActor(FPurrEntity{ Of[0], Of[1] }) : nullptr;
}

void UPurrMatch::Show(const FPurrEntity& Entity, AActor* Actor)
{
	Shown.Add(Entity, FShown{ Actor });
}

purr_unreal_status UPurrMatch::StatusNow() const
{
	purr_unreal_status Status = {};
	if (Match)
	{
		Native().status(Match, &Status);
	}
	if (Status.start_held && EPurrSessionState(Status.state) == EPurrSessionState::Offline)
	{
		Status.state = uint32(EPurrSessionState::Connecting); // As a start that isn't held is at once
	}
	return Status;
}

FPurrStatus UPurrMatch::ReadStatus() const
{
	const purr_unreal_status Now = StatusNow();
	FPurrStatus Out;
	Out.State = EPurrSessionState(Now.state);
	Out.bServer = Now.server != 0;
	Out.bOpen = Now.open != 0;
	Out.Consensus = Now.consensus;
	Out.Match = Now.match;
	Out.Player = int32(Now.player);
	Out.PingMs = int32(Now.ping_ms);
	Out.Tick = int32(Now.predicted_tick);
	Out.AheadTicks = int32(Now.ahead_ticks);
	Out.JoinProgress = Now.join_progress;
	Out.DelayTicks = int32(Now.delay_ticks);
	Out.Desyncs = Now.resyncs;
	Out.SentRate = Now.sent_rate;
	Out.ReceivedRate = Now.received_rate;
	Out.AgainRate = Now.again_rate;
	Out.Room = UTF8_TO_TCHAR(Now.room);
	Out.Message = UTF8_TO_TCHAR(Now.message);
	if (Match)
	{
		Out.Players.SetNumZeroed(int32(Native().players(Match, nullptr, 0)));
		Native().players(Match, reinterpret_cast<uint32_t*>(Out.Players.GetData()), uint32(Out.Players.Num()));
	}
	return Out;
}

int32 UPurrMatch::GetTick() const
{
	return int32(StatusNow().predicted_tick);
}

FString UPurrMatch::GetRoom() const
{
	return UTF8_TO_TCHAR(StatusNow().room);
}

FString UPurrMatch::GetRegion() const
{
	return UTF8_TO_TCHAR(StatusNow().region);
}

TArray<FPlayerID> UPurrMatch::GetPlayers() const
{
	TArray<FPlayerID> Players;
	for (uint32 Number = 0; Match && (Number = Native().player_at(Match, uint32(Players.Num()))) != 0; )
	{
		Players.Add(FPlayerID{ int32(Number) });
	}
	return Players;
}

EPurrSessionState UPurrMatch::GetState() const
{
	return EPurrSessionState(StatusNow().state);
}

float UPurrMatch::GetJoinProgress() const
{
	return StatusNow().join_progress;
}

int32 UPurrMatch::GetPing() const
{
	const purr_unreal_status Now = StatusNow();
	return EPurrSessionState(Now.state) == EPurrSessionState::Connected && !Now.server ? int32(Now.ping_ms) : 0;
}

bool UPurrMatch::IsServer() const
{
	return StatusNow().server != 0;
}

bool UPurrMatch::IsMine(const FPurrEntity& Entity) const
{
	const uint32 Row = RowOf(Entity);
	purr_unreal_entity Now;
	return Row != PURR_UNREAL_NONE && Native().entity(Match, Row, &Now) && Now.mine;
}

bool UPurrMatch::Ask(const FAsked& Asked)
{
	const int32 What = Asked.What;
	const bool bStarts = What == PURR_UNREAL_START || What == PURR_UNREAL_OPEN || What == PURR_UNREAL_JOIN || What == PURR_UNREAL_CONNECT;
	const bool bWaits = !Match || IsTravelling(); // The match it's of comes with the next level
	if ((What == PURR_UNREAL_JOIN || What == PURR_UNREAL_CONNECT) && Asked.Text.IsEmpty() && (bWaits || Asked.Done.IsBound())) // A match would refuse it only then
	{
		const TCHAR* Why = What == PURR_UNREAL_JOIN ? TEXT("Enter the match's code.") : TEXT("Enter the match's address.");
		if (!Asked.Done.ExecuteIfBound(Failed(EPurrDisconnectReason::Failed, Why)))
		{
			UE_LOG(LogPurr, Error, TEXT("%s: %s"), Called(What), Why);
		}
		return false;
	}
	if (bStarts && !Asked.Level.IsEmpty())
	{
		return AskUnder(Asked);
	}
	if (bStarts && bWaits)
	{
		const FAsked One = Asked; // It may be told by who is forgotten
		ForgetEarly();
		Early = One;
		return true;
	}
	const bool bTakesBack = What == PURR_UNREAL_LEAVE && ForgetEarly();
	if (!Match)
	{
		if (!bTakesBack)
		{
			UE_LOG(LogPurr, Error, TEXT("%s: this level has no match. A level with simulated Actors has one: check IsRunning first."), Called(What));
		}
		return bTakesBack;
	}
	const FPurrSessionDone Done = Asked.Done;
	FPurrSessionDone Forgotten;
	if (bStarts && Early.IsSet()) // A menu's or the start flags', for a first frame that has this instead
	{
		Forgotten = Early->Done;
		Early.Reset();
	}
	ON_SCOPE_EXIT { Forgotten.ExecuteIfBound(Failed(EPurrDisconnectReason::Left, Replaced)); }; // Last, as it may ask for another
	const purr_unreal_api& Api = Native();
	const uint32 Request = Api.request(Match, purr_unreal_ask(What), TCHAR_TO_UTF8(*Asked.Text), uint32(Asked.Number));
	const FString Why = Request ? FString() : FString(UTF8_TO_TCHAR(Api.refused(Match)));
	if (StatusNow().start_held) // The next request would start it as well as the next frame
	{
		SayOpening(Api);
	}
	if (!Request)
	{
		Done.ExecuteIfBound(Failed(EPurrDisconnectReason::Failed, Why)); // The Output Log has it too
		return false;
	}
	if (bStarts)
	{
		LastAsk = Request;
		UnderAsk = Under == EUnder::Asks ? Request : 0; // Of the same match, whichever was asked last
	}
	if (Done.IsBound())
	{
		Awaited.Emplace(Request, Done);
	}
	if (bStarts && Starting && GetGameInstance()->GetWorld() && GetGameInstance()->GetWorld()->IsPlayInEditor())
	{
		Starting(*this, What == PURR_UNREAL_START && !Asked.Number);
	}
	return true;
}

// Whoever asked first is told that another call took its place
bool UPurrMatch::ForgetEarly()
{
	if (!Early.IsSet())
	{
		return false;
	}
	const FPurrSessionDone Done = Early->Done;
	Early.Reset();
	Done.ExecuteIfBound(Failed(EPurrDisconnectReason::Left, Replaced));
	return true;
}

bool UPurrMatch::AskUnder(FAsked Asked)
{
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const FString Level = LevelNamed(Asked.Level), Named = MoveTemp(Asked.Level);
	Asked.Level.Reset();
	if (World && (IsTravelling() || Level == LevelOf(*World))) // That level is here, or on its way
	{
		return Ask(Asked);
	}
	FString Why;
	ForgetEarly();
	TellAwaited(Replaced);
	if (Level.IsEmpty() || !World)
	{
		Why = FString::Printf(TEXT("There is no level named %s with a match to play."), *Named);
	}
	else if (!LoadLevel(Level, *World, true))
	{
		Why = FString::Printf(TEXT("The match of %s couldn't start. The level needs a simulated Actor. The Output Log has any other error."), *Named);
	}
	if (!Why.IsEmpty())
	{
		UE_LOG(LogPurr, Error, TEXT("%s: %s"), Called(Asked.What), *Why);
		Asked.Done.ExecuteIfBound(Failed(EPurrDisconnectReason::Failed, Why));
		return false;
	}
	bOtherBuilt = !FPlatformProperties::RequiresCookedData();
	Levels[0] = Level;
	LevelNumber = INDEX_NONE; // Unreal has none of the match's
	Under = EUnder::Asks;
	// A match that refuses it at once is over before who asked is told, who may ask another
	const FPurrSessionDone Done = Asked.Done;
	Asked.Done.BindLambda([&Why](const FPurrSessionResult& Refused) { Why = Refused.Message; });
	if (!Ask(Asked))
	{
		Stop();
		Done.ExecuteIfBound(Failed(EPurrDisconnectReason::Failed, Why));
		return false;
	}
	Awaited.Last().Value = Done;
	return true;
}

bool UPurrMatch::Open(int32 Port, const FString& Code)
{
	return Ask(PURR_UNREAL_OPEN, Code.TrimStartAndEnd(), Port);
}

bool UPurrMatch::Close()
{
	return Ask(PURR_UNREAL_CLOSE);
}

bool UPurrMatch::Join(const FString& Code)
{
	return Ask(PURR_UNREAL_JOIN, Code.TrimStartAndEnd());
}

bool UPurrMatch::ConnectTo(const FString& Address, int32 Port)
{
	return Ask(PURR_UNREAL_CONNECT, Address.TrimStartAndEnd(), Port);
}

void UPurrMatch::Open(FPurrSessionDone Done, int32 Port, const FString& Code)
{
	Ask(FAsked{ PURR_UNREAL_OPEN, Code.TrimStartAndEnd(), Port, MoveTemp(Done) });
}

void UPurrMatch::Open(const FString& Level, FPurrSessionDone Done, int32 Port, const FString& Code)
{
	Ask(FAsked{ PURR_UNREAL_OPEN, Code.TrimStartAndEnd(), Port, MoveTemp(Done), Level });
}

void UPurrMatch::Join(const FString& Code, FPurrSessionDone Done)
{
	Ask(FAsked{ PURR_UNREAL_JOIN, Code.TrimStartAndEnd(), 0, MoveTemp(Done) });
}

void UPurrMatch::Join(const FString& Code, const FString& Level, FPurrSessionDone Done)
{
	Ask(FAsked{ PURR_UNREAL_JOIN, Code.TrimStartAndEnd(), 0, MoveTemp(Done), Level });
}

void UPurrMatch::ConnectTo(const FString& Address, int32 Port, FPurrSessionDone Done)
{
	Ask(FAsked{ PURR_UNREAL_CONNECT, Address.TrimStartAndEnd(), Port, MoveTemp(Done) });
}

void UPurrMatch::ConnectTo(const FString& Address, int32 Port, const FString& Level, FPurrSessionDone Done)
{
	Ask(FAsked{ PURR_UNREAL_CONNECT, Address.TrimStartAndEnd(), Port, MoveTemp(Done), Level });
}

bool UPurrMatch::Leave()
{
	return Ask(PURR_UNREAL_LEAVE);
}

bool UPurrMatch::KickPlayer(FPlayerID Player, const FString& Reason)
{
	return Ask(PURR_UNREAL_KICK, Reason, Player.Number);
}

bool UPurrMatch::KickAll(const FString& Reason)
{
	return Ask(PURR_UNREAL_KICK_ALL, Reason);
}

bool UPurrMatch::BanPlayer(FPlayerID Player, const FString& Reason)
{
	return Ask(PURR_UNREAL_BAN, Reason, Player.Number);
}

bool UPurrMatch::UnbanPlayer(FPlayerID Player)
{
	return Ask(PURR_UNREAL_UNBAN, FString(), Player.Number);
}

bool UPurrMatch::EndMatch()
{
	return Ask(PURR_UNREAL_END);
}

TStatId UPurrMatch::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UPurrMatch, STATGROUP_Tickables);
}

ETickableTickType UPurrMatch::GetTickableTickType() const
{
	return IsTemplate() ? ETickableTickType::Never : ETickableTickType::Conditional;
}

UWorld* UPurrMatch::GetTickableGameObjectWorld() const
{
	return GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
}
