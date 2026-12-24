#include "PurrMatch.h"

#include "Engine/GameInstance.h"
#include "Engine/Console.h"
#include "Engine/Engine.h"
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
#include "PurrBody.h"
#include "PurrGiven.h"
#include "PurrInput.h"
#include "PurrMirror.h"
#include "PurrModule.h"
#include "PurrSettings.h"
#include "PurrStarts.h"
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

	void Hear(void* Of, purr_unreal_log_kind Kind, const char* Text, uint32_t Size)
	{
		const FString Line = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Text), int32(Size));
		switch (Kind)
		{
		case PURR_UNREAL_LOG_ERROR: UE_LOG(LogPurr, Error, TEXT("%s"), *Line); break;
		case PURR_UNREAL_LOG_WARNING: UE_LOG(LogPurr, Warning, TEXT("%s"), *Line); break;
		case PURR_UNREAL_LOG_GAME: UE_LOG(LogPurr, Log, TEXT("%s"), *Line); break;
		// The Output Log is for what needs fixing
		case PURR_UNREAL_LOG_NOTE: if (UPurrMatch::Edits) UPurrMatch::Edits->TookIn(*static_cast<UPurrMatch*>(Of), FString()); break;
		case PURR_UNREAL_LOG_OVER: if (UPurrMatch::Edits) UPurrMatch::Edits->TookIn(*static_cast<UPurrMatch*>(Of), Line); break;
		}
	}
}

bool UPurrMatch::Start(const FString& Folder)
{
	// With nothing said it's the match this machine was in, or else the one of its level
	const UWorld* Here = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	const FString Place = Match && Folder.IsEmpty() ? MatchFolder : FPaths::ConvertRelativePathToFull(!Folder.IsEmpty() ? Folder
		: FPlatformProperties::RequiresCookedData() && Here ? StagedFolder() / StagedName(Here->GetOutermost()->GetName()) : FPaths::GetPath(LevelFile()));
	if (Match && Place == MatchFolder && StatusNow().disconnects && GetState() == EPurrSessionState::Offline)
	{
		return Ask(PURR_UNREAL_START, FString(), 0); // It left one, or couldn't join it
	}
	if (Match)
	{
		UE_LOG(LogPurr, Error, TEXT("The match is already running. Call Stop before starting another."));
		return false;
	}
	FString Why;
	const purr_unreal_api* Api = FPurrModule::Native(Why);
	if (Api)
	{
		const UPurrSettings* Settings = GetDefault<UPurrSettings>();
		char Words[2048] = "";
		Match = Api->open(TCHAR_TO_UTF8(*Place), TCHAR_TO_UTF8(*Settings->ProjectKey.TrimStartAndEnd()),
			Settings->HostingMode == EPurrHostingMode::Consensus, TCHAR_TO_UTF8(*Settings->Region.TrimStartAndEnd()),
			TCHAR_TO_UTF8(FPurrStarts::Any() ? *FPurrStarts::Room() : TEXT("")), Words, sizeof Words);
		Why = UTF8_TO_TCHAR(Words);
	}
	if (!Match)
	{
		UE_LOG(LogPurr, Error, TEXT("%s"), *Why);
		return false;
	}
	Said.Reset();
#if !UE_BUILD_SHIPPING
	ConsoleFolder = Place;
#endif
	Input = MakeShared<FPurrInput>(Place);
	if (Given)
	{
		Given->Again();
	}
	UWorld* World = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	bProfiling = false;
	ProfiledFrames = 0;
	ProfiledFrameMs = ProfiledShowMs = 0;
	Mirror = MakeShared<FPurrMirror>(World, Place);
	MatchFolder = Place;
	StartedIn = World;
	Levels = { World ? UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) : FString() };
	StreamsLoaded.Reset();
	LevelNumber = 0;
	LevelsOf = 0;
	ReadLevels();
	bLevelSeen = bStartHeld = false;
	Opening.Reset();
	Disconnects = StatusNow().disconnects;
	Registering.Reset();
	// With no project there is nothing to register: any run of the editor's program has rooms, -game as well
	Native().consensus_registers(Match, bool(Register) || (WITH_EDITOR && GetDefault<UPurrSettings>()->ProjectKey.TrimStartAndEnd().IsEmpty()));
	if (KeepSeconds > 0)
	{
		KeepTicks(KeepSeconds);
	}
	SetDesyncCheck(GetDefault<UPurrSettings>()->bDesyncCheck);
	Native().correction_smoothing(Match, GetCorrectionSmoothing());
	bChecksJoins = !GetDefault<UPurrSettings>()->Authenticator.IsNull();
	if (bChecksJoins)
	{
		MakeAuthenticator();
		Native().authenticates(Match, true);
	}
	if (Edits)
	{
		Edits->Began(*this, Place);
	}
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
TFunction<void(UPurrMatch&)> UPurrMatch::Starting;
IPurrEdits* UPurrMatch::Edits = nullptr;

void UPurrMatch::ShareEdits(const FString& Machine, bool bAccepts)
{
	Native().share(Match, TCHAR_TO_UTF8(*Machine), bAccepts);
}

bool UPurrMatch::SayOfEdits(uint32 Word, TConstArrayView<uint8> Bytes)
{
	return Native().share_say(Match, Word, Bytes.GetData(), uint32(Bytes.Num()));
}

void UPurrMatch::TakeBuildsFrom(const FString& Folder)
{
	Native().builds_from(Match, Folder.IsEmpty() ? nullptr : TCHAR_TO_UTF8(*Folder));
}

void UPurrMatch::FollowEdits()
{
	const uint8* Bytes = nullptr;
	uint32 Size = 0;
	while (const uint32 Event = Edits && Match ? Native().share_next(Match, &Bytes, &Size) : 0)
	{
		Edits->Told(*this, Event, TArray<uint8>(Bytes, int32(Size))); // Its answer may bring the next, which these go with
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

// Who joins, where the project names an authenticator: what the match asks of it now. notes/authentication.md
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
			Prove(nullptr, TEXT("This game can't say who its player is."));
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
			Answer(Id, FString(), TEXT("The host couldn't check this player. Try again."));
		}
	}
}

void UPurrMatch::Prove(const FString* Payload, const FString& Message)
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
		Native().prove_failed(Match, TCHAR_TO_UTF8(*Message));
	}
}

void UPurrMatch::Answer(uint64 Player, const FString& Account, const FString& Message)
{
	if (Checks)
	{
		Checks(Player, Account, Message);
		return;
	}
	const FTCHARToUTF8 Bytes(*Account, Account.Len());
	Native().check_answer(Match, Player, Account.IsEmpty() ? nullptr : Bytes.Get(), uint32(Bytes.Length()), TCHAR_TO_UTF8(*Message));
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
		if (First >= 0 && Bit < 128) Devices.keys[Bit / 8] &= uint8(~(1u << (Bit % 8)));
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
			for (const FString& Arg : Args)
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
		if (Edits)
		{
			Edits->Ended(*this);
		}
		Native().close(Match);
		Given.Reset(); // It may point at that match's Actors
	}
	Match = nullptr;
	Opening.Reset();
	Authenticator = nullptr;
	Mirror.Reset();
	Shown.Reset();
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

// A level with simulated Actors plays its match
void UPurrMatch::Begin(UWorld* World)
{
	const FString Level = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	// The level the match opened: the match goes on, and shows its Actors here
	if (Match && !Opening.IsEmpty() && FPackageName::GetShortName(Level).Equals(FPackageName::GetShortName(Opening), ESearchCase::IgnoreCase))
	{
		Opening.Reset();
		Sought.Reset();
		Given.Reset(); // It may point at the last level's Actors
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
			Early.Emplace().What = PURR_UNREAL_OPEN;
		}
		Stop();
	}
	bool bMay = false;
	const bool bHas = Has(World, bMay);
	if (!bHas && !bMay)
	{
		return;
	}
	if (FPlatformProperties::RequiresCookedData())
	{
		const FString Place = StagedFolder() / StagedName(Level);
		if (!FPaths::DirectoryExists(Place))
		{
			if (bHas)
			{
				UE_LOG(LogPurr, Error, TEXT("This game was packaged without the match of the level %s. Package it again, and look for Purr's errors in the cook's log."), *Level);
			}
			return;
		}
		Stop();
		Start(Place);
		AskByFlags();
		return;
	}
	Stop(); // Before a build, which a match that runs would take in
	if (BuildLevel && World->IsPlayInEditor() && !BuildLevel(Level))
	{
		return;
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
		return;
	}
	if (Start(FString()) && Starting && World->IsPlayInEditor())
	{
		Starting(*this);
	}
	AskByFlags();
}

// What the start flags have this game ask as its first match starts, where its own code has asked nothing
void UPurrMatch::AskByFlags()
{
	const UPurrSettings* Settings = GetDefault<UPurrSettings>();
	if (!Match || bFlagsAsked)
	{
		return;
	}
	bFlagsAsked = true;
	if (!Early.IsSet() && FPurrStarts::Has(Settings->StartServerFlags))
	{
		Early.Emplace().What = PURR_UNREAL_OPEN;
	}
	else if (!Early.IsSet() && FPurrStarts::Has(Settings->StartClientFlags))
	{
		Early = TestRoomAsked();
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
	return FPurrStarts::Any();
}

bool UPurrMatch::JoinTestRoom()
{
	const FAsked Asked = TestRoomAsked();
	return Ask(Asked.What, Asked.Text, Asked.Port);
}

void UPurrMatch::Deinitialize()
{
	FWorldDelegates::OnWorldInitializedActors.RemoveAll(this);
	FWorldDelegates::LevelAddedToWorld.RemoveAll(this);
	if (GEngine)
	{
		GEngine->OnTravelFailure().RemoveAll(this);
	}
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
	if (Early->Waited > Seconds)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s is waiting for a match, and this level runs none. Open a level that has simulated Actors with Open Level, or call Leave to stop waiting."),
			Early->What == PURR_UNREAL_OPEN ? TEXT("Open") : Early->What == PURR_UNREAL_JOIN ? TEXT("Join") : TEXT("ConnectTo"));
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
			UE_LOG(LogPurr, Error, TEXT("The new match can't begin in this level, and begins in the one it was built from: %s."), UTF8_TO_TCHAR(Why));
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
	if (Early.IsSet() && !IsTravelling()) // With this level's match, before its first frame
	{
		const FAsked Asked = *Early;
		Early.Reset();
		Ask(Asked.What, Asked.Text, Asked.Port);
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
		Input->Read(Api, Player, Devices);
#if !UE_BUILD_SHIPPING
		if (!BoundKeys.IsEmpty() && !ConsoleShortcuts(Player, Devices)) return; // Another match's frames are the next ones
#endif
		Input->ReadActions(Api, Match, Player, GetTickableGameObjectWorld());
	}
	if (Given)
	{
		Given->Renew(Api, Match);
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
	const bool bRead = Api.frame(Match, DeltaSeconds, float(Screen.X), float(Screen.Y), &Devices);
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

	// While a level opens, its Actors wait for it
	if (const TSharedPtr<FPurrMirror> Its = Mirror; !FollowLevel(Api)) // What its Actors do may stop the match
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
		ProfiledFrames++;
		ProfiledFrameMs += (Shows - Began) * 1000;
		ProfiledShowMs += (FPlatformTime::Seconds() - Shows) * 1000;
	}

	if (Match)
	{
		RegisterBuild();
		FollowEdits();
	}

	// Last, as a handler may stop the match or ask for another
	const purr_unreal_status Status = StatusNow();
	bStartHeld = Match && Status.start_held;
	if (Status.disconnects != Disconnects)
	{
		Disconnects = Status.disconnects;
		OnDisconnected.Broadcast(EPurrDisconnectReason(Status.reason), UTF8_TO_TCHAR(Status.message));
	}
	if (Match && bChecksJoins)
	{
		Authenticate();
	}
}

// Opens the level of the scene the match shows, where Unreal has another, and says whether one is on its way. A scene of
// the match that is a level says which by UnrealLevel, which OpenLevel's lowering adds (notes/unreal/scene-loads.md)
bool UPurrMatch::FollowLevel(const purr_unreal_api& Api)
{
	if (const uint64 Now = Api.build(Match); Now && Now != LevelsOf)
	{
		if (LevelsOf)
		{
			ReadLevels();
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
// the mirror's once Unreal shows it, and wait until then (notes/unreal/scene-loads.md)
void UPurrMatch::FollowStreams(const purr_unreal_api& Api)
{
	const uint32 Type = Streams.Num() > 1 ? Api.type(Match, "UnrealStream") : 0;
	if (!Type)
	{
		return;
	}
	TSet<int32> Wanted;
	purr_unreal_rows Section;
	purr_unreal_field Which;
	if (Api.rows(Match, Type, &Section) && Section.values && Api.field(Match, Type, "which", &Which) && Which.size == sizeof(int32)
		&& Which.offset + sizeof(int32) <= Section.stride)
	{
		for (uint32 k = 0; k < Section.count; k++)
		{
			int32 Number = 0;
			FMemory::Memcpy(&Number, Section.values + SIZE_T(k) * Section.stride + Which.offset, sizeof Number);
			if (Streams.IsValidIndex(Number) && Number > 0)
			{
				Wanted.Add(Number);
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
	for (const int32 Number : Wanted)
	{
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
	}
}

float UPurrMatch::KeepSeconds = 0;
bool UPurrMatch::bProfiled = false;

// purr/embed.h lays it out, by purr_embed_profile_of
bool UPurrMatch::ReadProfile(FPurrProfile& Out) const
{
	uint32 Size = 0;
	const uint8* Bytes = Match && ProfiledFrames ? Native().profile_of(Match, &Size) : nullptr;
	if (!Bytes)
	{
		return false;
	}
	FMemoryReaderView Ar(TConstArrayView<uint8>(Bytes, int32(Size)));
	uint32 Version = 0, Systems = 0, Views = 0;
	Out = FPurrProfile();
	Ar << Version << Out.Ticks << Out.SystemsMs << Out.AfterMs << Systems << Views;
	const auto Text = [&Ar, Bytes](FString& To)
	{
		uint16 Count = 0;
		Ar << Count;
		const int64 At = Ar.Tell();
		if (Ar.IsError() || At + Count > Ar.TotalSize())
		{
			Ar.SetError();
			return;
		}
		To = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Bytes + At), Count);
		Ar.Seek(At + Count);
	};
	for (uint32 i = 0; Version == 1 && i < Systems + Views && !Ar.IsError(); i++)
	{
		FPurrProfileRow& Row = (i < Systems ? Out.Systems : Out.Views).AddDefaulted_GetRef();
		uint32 Line = 0, Column = 0;
		Ar << Row.Revision << Row.Runs << Row.Ms << Row.LastMs << Line << Column;
		Row.Line = int32(Line);
		Text(Row.Name);
		Text(Row.File);
	}
	Ar << Out.TicksAgain << Out.AgainMs;
	Out.At = FPlatformTime::Seconds();
	Out.Frames = ProfiledFrames;
	Out.FrameMs = ProfiledFrameMs;
	Out.ShowMs = ProfiledShowMs;
	return Version == 1 && !Ar.IsError();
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
	Out.Hash = Is.hash;
	Out.Got = Is.got;
	Out.Expected = Is.expected;
	Out.Why = UTF8_TO_TCHAR(Is.why);
	Out.Refused = UTF8_TO_TCHAR(Is.refused);
	return Out;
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
	Why = GetTravel().Refused;
	Why = Why.IsEmpty() ? FString::Printf(TEXT("Can't replay %s. Choose a .purrrec file saved by this game."), *File) : Why;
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
	char Told[512] = "";
	uint32 Size = 0;
	const uint8* Saved = Native().checkpoint_save(Match, &Size, Told, sizeof Told);
	Message = UTF8_TO_TCHAR(Told);
	if (Saved)
	{
		Bytes.Append(Saved, int32(Size));
	}
	return Saved != nullptr;
}

bool UPurrMatch::LoadCheckpoint(const TArray<uint8>& Bytes, FString& Message)
{
	Message = Match ? TEXT("The checkpoint is empty.") : TEXT("No match is running.");
	if (!Match || Bytes.IsEmpty())
	{
		return false;
	}
	char Told[512] = "";
	const bool bLoaded = Native().checkpoint_load(Match, Bytes.GetData(), uint32(Bytes.Num()), Told, sizeof Told);
	Message = UTF8_TO_TCHAR(Told);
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

bool UPurrMatch::CanChange() const
{
	return Match && StatusNow().in_match && IsServer() && GetTravel().State != FPurrTravel::EState::Replay;
}

bool UPurrMatch::CanEdit(const UObject& Of, const FProperty& Property) const
{
	return !Match || !Mirror || Mirror->CanEdit(Of, Property, CanChange());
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

bool UPurrMatch::SetInput(const UScriptStruct& Struct, const void* Value)
{
	if (!Given)
	{
		Given = MakeShared<FPurrGiven>();
	}
	return Given->Set(Struct, Value) && (!Match || Given->Give(Native(), Match));
}

bool UPurrMatch::Command(const FPurrEntity& Entity, const FString& Name, TConstArrayView<Purr::FArgument> Arguments, FString& Why)
{
	if (!Match)
	{
		Why = TEXT("no match is running");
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
	Out.Confirmed = int32(Now.verified_tick);
	Out.DelayTicks = int32(Now.delay_ticks);
	Out.Again = Now.again_ticks;
	Out.Desyncs = Now.resyncs;
	Out.Sent = Now.sent_bytes;
	Out.Received = Now.received_bytes;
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

EPurrSessionState UPurrMatch::GetState() const
{
	return EPurrSessionState(StatusNow().state);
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

bool UPurrMatch::Ask(int32 What, const FString& Text, int32 Number)
{
	const bool bStarts = What == PURR_UNREAL_OPEN || What == PURR_UNREAL_JOIN || What == PURR_UNREAL_CONNECT;
	if (bStarts && (!Match || IsTravelling())) // The match it's of comes with the next level
	{
		Early = FAsked{ What, Text, Number };
		return true;
	}
	const bool bTakesBack = What == PURR_UNREAL_LEAVE && Early.IsSet();
	if (bTakesBack)
	{
		Early.Reset();
	}
	if (!Match)
	{
		if (!bTakesBack)
		{
			UE_LOG(LogPurr, Error, TEXT("%s: no match is running. A level with simulated Actors starts one: check IsRunning first."), What == PURR_UNREAL_CLOSE ? TEXT("Close") : TEXT("Leave"));
		}
		return bTakesBack;
	}
	if (bStarts)
	{
		Early.Reset(); // The start flags', for a first frame that has this instead
	}
	const purr_unreal_api& Api = Native();
	const bool bAsked = Api.request(Match, purr_unreal_ask(What), TCHAR_TO_UTF8(*Text), uint32(Number));
	if (StatusNow().start_held == 2) // The next request would start it as well as the next frame
	{
		SayOpening(Api);
	}
	return bAsked;
}

bool UPurrMatch::Open(int32 Port)
{
	if (Port < 0 || Port > 65535)
	{
		UE_LOG(LogPurr, Error, TEXT("Open: %d is no port. Give one from 1 to 65535, or 0 for the default."), Port);
		return false;
	}
	if (Match && !IsTravelling() && !IsServer() && GetState() != EPurrSessionState::Offline)
	{
		UE_LOG(LogPurr, Warning, TEXT("Open: this machine is in a match already%s, so nothing opens. Call Leave first to open one of its own."),
			GetRoom().IsEmpty() ? TEXT("") : *FString::Printf(TEXT(", in the room %s"), *GetRoom()));
		return false;
	}
	return Ask(PURR_UNREAL_OPEN, FString(), Port);
}

bool UPurrMatch::Close()
{
	return Ask(PURR_UNREAL_CLOSE, FString(), 0);
}

bool UPurrMatch::Join(const FString& Code)
{
	const FString Trimmed = Code.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		UE_LOG(LogPurr, Error, TEXT("Join: the room's code is empty. Give the code the host's GetRoom says."));
		return false;
	}
	return Ask(PURR_UNREAL_JOIN, Trimmed, 0);
}

bool UPurrMatch::ConnectTo(const FString& Address, int32 Port)
{
	const FString Trimmed = Address.TrimStartAndEnd();
	if (Trimmed.IsEmpty() || Port < 1 || Port > 65535)
	{
		UE_LOG(LogPurr, Error, TEXT("ConnectTo: \"%s\" port %d can't be connected to. Give the machine's address, as in \"192.168.1.20\" or \"192.168.1.20/0\" for a dedicated server, and a port from 1 to 65535."), *Trimmed, Port);
		return false;
	}
	return Ask(PURR_UNREAL_CONNECT, Trimmed, Port);
}

bool UPurrMatch::Leave()
{
	return Ask(PURR_UNREAL_LEAVE, FString(), 0);
}

bool UPurrMatch::AskAsHost(int32 What, const TCHAR* Name, const FString& Text, const FPlayerID* Player)
{
	if (!Match)
	{
		UE_LOG(LogPurr, Error, TEXT("%s: no match is running. A level with simulated Actors starts one: check IsRunning first."), Name);
		return false;
	}
	const purr_unreal_status Now = StatusNow();
	if (!Now.server)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s: %s, so this does nothing. %s"), Name,
			Now.consensus ? TEXT("no machine runs a Consensus room's match") : TEXT("another machine runs this match"),
			Now.consensus ? TEXT("Simulated code can end it with Match::Finish(), and nobody can be sent out of it.") : TEXT("Check IsServer first: only the machine others joined can."));
		return false;
	}
	if (Player && Player->Number <= 0)
	{
		UE_LOG(LogPurr, Error, TEXT("%s: the player is nobody. Give one of the match's, as an Actor's OwnerId is where a player owns it."), Name);
		return false;
	}
	if (Player && uint32(Player->Number) == Now.player && What != PURR_UNREAL_UNBAN)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s: player %d is this machine's own, who runs the match, so this does nothing. Call EndMatch to end it for everyone."), Name, Player->Number);
		return false;
	}
	return Ask(What, Text, Player ? Player->Number : 0);
}

bool UPurrMatch::KickPlayer(FPlayerID Player, const FString& Reason)
{
	return AskAsHost(PURR_UNREAL_KICK, TEXT("KickPlayer"), Reason, &Player);
}

bool UPurrMatch::KickAll(const FString& Reason)
{
	return AskAsHost(PURR_UNREAL_KICK_ALL, TEXT("KickAll"), Reason);
}

bool UPurrMatch::BanPlayer(FPlayerID Player, const FString& Reason)
{
	return AskAsHost(PURR_UNREAL_BAN, TEXT("BanPlayer"), Reason, &Player);
}

bool UPurrMatch::UnbanPlayer(FPlayerID Player)
{
	return AskAsHost(PURR_UNREAL_UNBAN, TEXT("UnbanPlayer"), FString(), &Player);
}

bool UPurrMatch::EndMatch()
{
	return AskAsHost(PURR_UNREAL_END, TEXT("EndMatch"), FString());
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
