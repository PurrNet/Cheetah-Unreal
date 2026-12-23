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
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PurrGiven.h"
#include "PurrInput.h"
#include "PurrMirror.h"
#include "PurrModule.h"
#include "PurrSettings.h"
#include "Simulated.h"

namespace
{
	const purr_unreal_api& Native()
	{
		FString Why;
		return *FPurrModule::Native(Why); // A match runs, so it was loaded
	}

	void Hear(void*, purr_unreal_log_kind Kind, const char* Text, uint32_t Size)
	{
		const FString Line = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Text), int32(Size));
		switch (Kind)
		{
		case PURR_UNREAL_LOG_ERROR: UE_LOG(LogPurr, Error, TEXT("%s"), *Line); break;
		case PURR_UNREAL_LOG_WARNING: UE_LOG(LogPurr, Warning, TEXT("%s"), *Line); break;
		case PURR_UNREAL_LOG_GAME: UE_LOG(LogPurr, Log, TEXT("%s"), *Line); break;
		case PURR_UNREAL_LOG_NOTE: break; // The Output Log is for what needs fixing
		}
	}
}

bool UPurrMatch::Start(const FString& Folder)
{
	if (Match)
	{
		UE_LOG(LogPurr, Error, TEXT("The match is already running. Call Stop before starting another."));
		return false;
	}
	const FString Place = FPaths::ConvertRelativePathToFull(Folder.IsEmpty() ? FPaths::GetPath(LevelFile()) : Folder);
	FString Why;
	const purr_unreal_api* Api = FPurrModule::Native(Why);
	if (Api)
	{
		const UPurrSettings* Settings = GetDefault<UPurrSettings>();
		char Words[2048] = "";
		Match = Api->open(TCHAR_TO_UTF8(*Place), TCHAR_TO_UTF8(*Settings->ProjectKey.TrimStartAndEnd()),
			Settings->HostingMode == EPurrHostingMode::Consensus, TCHAR_TO_UTF8(*Settings->Region.TrimStartAndEnd()), Words, sizeof Words);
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
	Mirror = MakeShared<FPurrMirror>(World, Place);
	MatchFolder = Place;
	Levels = { World ? UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) : FString() };
	TArray<FString> Fields;
	FFileHelper::LoadFileToStringArray(Fields, *(Place / TEXT("game.fields")));
	Streams = { FString() };
	StreamsLoaded.Reset();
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
	bLevelSeen = false;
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
	const TSoftClassPtr<UMatchAuthenticator>& Named = GetDefault<UPurrSettings>()->Authenticator;
	bChecksJoins = !Named.IsNull();
	if (bChecksJoins)
	{
		UClass* Class = Named.LoadSynchronous();
		if (Class && !Class->HasAnyClassFlags(CLASS_Abstract))
		{
			Authenticator = NewObject<UMatchAuthenticator>(this, Class);
		}
		else
		{
			UE_LOG(LogPurr, Error, TEXT("The authenticator %s %s, so nobody can join this game's matches. Choose another in Project Settings > Plugins > PurrNet Cheetah > Authenticator."),
				*Named.ToString(), Class ? TEXT("is abstract") : TEXT("isn't in the project"));
		}
		Native().authenticates(Match, true);
	}
	return true;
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
			FJoiningPlayer Player;
			Player.Id = Id;
			Authenticator->ValidateClientPayload(FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(Proof), int32(Size)), Player);
		}
		else
		{
			Answer(Id, FString(), TEXT("The host couldn't check this player. Try again."));
		}
	}
}

void UPurrMatch::Prove(const FString* Payload, const FString& Message)
{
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
	const FTCHARToUTF8 Bytes(*Account, Account.Len());
	Native().check_answer(Match, Player, Account.IsEmpty() ? nullptr : Bytes.Get(), uint32(Bytes.Length()), TCHAR_TO_UTF8(*Message));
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

void UPurrMatch::ConsoleShortcuts(const APlayerController* Player, purr_unreal_input& Devices)
{
	const UPlayerInput* Keyboard = Player ? Player->PlayerInput.Get() : nullptr;
	if (!Keyboard || Keyboard->IsPressed(EKeys::LeftShift) || Keyboard->IsPressed(EKeys::RightShift) ||
		Keyboard->IsPressed(EKeys::LeftAlt) || Keyboard->IsPressed(EKeys::RightAlt) ||
		Keyboard->IsPressed(EKeys::LeftControl) || Keyboard->IsPressed(EKeys::RightControl) ||
		Keyboard->IsPressed(EKeys::LeftCommand) || Keyboard->IsPressed(EKeys::RightCommand)) return;
	static const FKey Keys[] = { EKeys::F1, EKeys::F2, EKeys::F3, EKeys::F4, EKeys::F5, EKeys::F6,
		EKeys::F7, EKeys::F8, EKeys::F9, EKeys::F10, EKeys::F11, EKeys::F12 };
	const purr_unreal_api& Api = Native();
	const int32 First = Api.key("f1");
	for (const int32 Index : BoundKeys)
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
	}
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
		Native().close(Match);
		Given.Reset(); // It may point at that match's Actors
	}
	Match = nullptr;
	Authenticator = nullptr;
	Mirror.Reset();
	Rows.Reset();
	Shown.Reset();
}

FString UPurrMatch::LevelFile()
{
	return FPaths::ProjectIntermediateDir() / TEXT("Purr/level.txt");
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
}

// A level with simulated Actors plays its match
void UPurrMatch::Begin(UWorld* World)
{
	const FString Level = UWorld::RemovePIEPrefix(World->GetOutermost()->GetName());
	// The level the match opened: the match goes on, and shows its Actors here
	if (Match && !Opening.IsEmpty() && FPackageName::GetShortName(Level).Equals(FPackageName::GetShortName(Opening), ESearchCase::IgnoreCase))
	{
		Opening.Reset();
		Given.Reset(); // It may point at the last level's Actors
		Shown.Reset();
		Rows.Reset();
		StreamsLoaded.Reset(); // Unreal let go of them with the last level, as the match did
		Mirror = MakeShared<FPurrMirror>(World, MatchFolder);
		return;
	}
	if (!TActorIterator<ASimulatedActor>(World))
	{
		return;
	}
	if (FPlatformProperties::RequiresCookedData())
	{
		const FString Place = StagedFolder() / StagedName(Level);
		if (!FPaths::DirectoryExists(Place))
		{
			UE_LOG(LogPurr, Error, TEXT("This game was packaged without the match of the level %s. Package it again, and look for Purr's errors in the cook's log."), *Level);
			return;
		}
		Stop();
		Start(Place);
		return;
	}
	FString Of;
	if (!FFileHelper::LoadFileToString(Of, *LevelFile(), FFileHelper::EHashOptions::None, FILEREAD_Silent))
	{
		return; // Its build failed, and the editor said why
	}
	if (Of != Level)
	{
		UE_LOG(LogPurr, Error, TEXT("The match was built from the level %s, and this is %s. Open this level in the editor and press Play."), *Of, *Level);
		return;
	}
	Stop();
	Start(FString());
}

void UPurrMatch::Deinitialize()
{
	FWorldDelegates::OnWorldInitializedActors.RemoveAll(this);
	Stop();
	Super::Deinitialize();
}

void UPurrMatch::Advance(float DeltaSeconds)
{
	if (!Match)
	{
		return;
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
		if (!BoundKeys.IsEmpty()) ConsoleShortcuts(Player, Devices);
#endif
		Input->ReadActions(Api, Match, Player, GetTickableGameObjectWorld());
	}
	if (Given)
	{
		Given->Renew(Api, Match);
	}
	++ViewFrame;
	const bool bRead = Api.frame(Match, DeltaSeconds, float(Screen.X), float(Screen.Y), &Devices);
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
	Api.log(Match, Hear, nullptr);
	const FString Problem = bRead ? FString() : FString(UTF8_TO_TCHAR(Api.last_error(Match)));
	if (!Problem.IsEmpty() && Problem != Said)
	{
		UE_LOG(LogPurr, Error, TEXT("The match can't be shown: %s. Build the game again."), *Problem);
	}
	Said = Problem;

	for (auto It = Shown.CreateIterator(); It; ++It)
	{
		AActor* Actor = It->Value.Get();
		const uint32* Row = RowOf(It->Key);
		if (!Actor || !Row)
		{
			It.RemoveCurrent();
			continue;
		}
		FTransform Place;
		if (PlaceOfRow(*Row, Place))
		{
			Actor->SetActorTransform(Place, false, nullptr, ETeleportType::TeleportPhysics);
		}
	}

	// While a level opens, its Actors wait for it
	if (const TSharedPtr<FPurrMirror> Shows = Mirror; !FollowLevel(Api)) // What its Actors do may stop the match
	{
		FollowStreams(Api); // ...and a streamed level's wait for it
		Shows->Update(Api, Match, [this](const FPurrEntity& Key) { return RowOf(Key) != nullptr; },
			[this](uint32 Row, FTransform& Place) { return PlaceOfRow(Row, Place); });
	}

	if (Match)
	{
		RegisterBuild();
	}

	// Last, as a handler may stop the match or ask for another
	const purr_unreal_status Status = StatusNow();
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
	const uint32 Type = Levels.Num() > 1 ? Api.type(Match, "UnrealLevel") : 0;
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
	const bool bFirst = !bLevelSeen;
	if (bLevelSeen && Key == LevelShown)
	{
		return !Opening.IsEmpty();
	}
	bLevelSeen = true;
	LevelShown = Key;
	if (bFirst && Level == 0) // The level the match began in, which Unreal has
	{
		return false;
	}
	if (!Levels.IsValidIndex(Level))
	{
		return !Opening.IsEmpty();
	}
	Opening = Levels[Level];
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
	Out.Differs = int32(Is.differs);
	Out.Unreadable = int32(Is.unreadable);
	Out.bPlaying = Is.playing != 0;
	Out.bBackground = Is.background != 0;
	Out.OtherBuild = Is.other_build;
	Out.Followed = Is.followed;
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

bool UPurrMatch::Change(const UObject& Of, const FProperty& Property, FString& Why)
{
	return Match && Mirror && Mirror->Give(Native(), Match, Of, Property, [this](uint32 Type, uint32 Offset, const FPurrEntity& Entity, TConstArrayView<uint8> Value)
	{
		return Native().change(Match, Type, Offset, Entity.Birth, Entity.Lineage, Value.GetData(), uint32(Value.Num()));
	}, Why);
}

bool UPurrMatch::PlaceOfRow(uint32 Row, FTransform& OutPlace) const
{
	const purr_unreal_api& Api = Native();
	OutPlace = FTransform::Identity;
	// A parent comes before its children or after, so the chain is walked up, as far as there are entities
	for (uint32 Left = Api.entity_count(Match); Row != PURR_UNREAL_NONE && Left > 0; Left--)
	{
		FVector3f Position, Scale;
		FQuat4f Rotation;
		purr_unreal_entity Entity;
		if (!Api.entity(Match, Row, &Entity) || !Api.read(Match, Row, "Transform", "localPosition", &Position, sizeof(float) * 3) ||
			!Api.read(Match, Row, "Transform", "localRotation", &Rotation, sizeof(float) * 4) ||
			!Api.read(Match, Row, "Transform", "localScale", &Scale, sizeof(float) * 3))
		{
			return false;
		}
		OutPlace = OutPlace * FTransform(FQuat(Rotation), FVector(Position), FVector(Scale));
		Row = Entity.parent;
	}
	return true;
}

// Batches and the Actor mirror already have row numbers. Only an explicit identity lookup needs
// this map. A row from a previous packet is a hint, verified even across swaps and rollback.
const uint32* UPurrMatch::RowOf(const FPurrEntity& Entity) const
{
	if (!Match) return nullptr;
	const uint32* Prior = Rows.Find(Entity);
	if (RowsFrame == ViewFrame) return Prior;
	const purr_unreal_api& Api = Native();
	purr_unreal_entity At;
	if (Prior && Api.entity(Match, *Prior, &At) && !At.local && At.birth == Entity.Birth && At.lineage == Entity.Lineage)
	{
		return Prior;
	}
	Rows.Reset();
	const uint32 Count = Api.entity_count(Match);
	Rows.Reserve(int32(Count));
	for (uint32 Row = 0; Row < Count; Row++)
	{
		if (Api.entity(Match, Row, &At) && !At.local) Rows.Add(FPurrEntity{ At.birth, At.lineage }, Row);
	}
	RowsFrame = ViewFrame;
	return Rows.Find(Entity);
}

bool UPurrMatch::GetPlace(const FPurrEntity& Entity, FTransform& OutPlace) const
{
	const uint32* Row = RowOf(Entity);
	return Row && PlaceOfRow(*Row, OutPlace);
}

bool UPurrMatch::ReadBytes(const FPurrEntity& Entity, const ANSICHAR* Component, const ANSICHAR* Field, void* Out, uint32 Size) const
{
	const uint32* Row = RowOf(Entity);
	return Row && Native().read(Match, *Row, Component, Field, Out, Size);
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
	static_assert(int32(Purr::FArgument::Struct) == PURR_UNREAL_STRUCT && int32(Purr::FArgument::List) == PURR_UNREAL_LIST, "the kinds are purr_unreal.h's");
	TArray<purr_unreal_value, TInlineAllocator<8>> Values;
	for (const Purr::FArgument& One : Arguments)
	{
		Values.Add({ purr_unreal_kind(One.Kind), One.Bytes.GetData(), One.Size, One.Count, One.Parts.IsEmpty() ? nullptr : One.Parts.GetData() }); // Inline, its data is never null itself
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
	Shown.Add(Entity, Actor);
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

bool UPurrMatch::IsServer() const
{
	return StatusNow().server != 0;
}

bool UPurrMatch::IsMine(const FPurrEntity& Entity) const
{
	const uint32* Row = RowOf(Entity);
	purr_unreal_entity Now;
	return Row && Native().entity(Match, *Row, &Now) && Now.mine;
}

bool UPurrMatch::Ask(int32 What, const FString& Text, int32 Port)
{
	if (!Match)
	{
		UE_LOG(LogPurr, Error, TEXT("No match is running. Call Start first."));
		return false;
	}
	return Native().request(Match, purr_unreal_ask(What), TCHAR_TO_UTF8(*Text), uint32(Port));
}

bool UPurrMatch::Open(int32 Port)
{
	if (Port < 0 || Port > 65535)
	{
		UE_LOG(LogPurr, Error, TEXT("Open: %d is no port. Give one from 1 to 65535, or 0 for the default."), Port);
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
