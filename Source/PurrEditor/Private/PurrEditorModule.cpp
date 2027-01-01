#include "Containers/Ticker.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IDesktopPlatform.h"
#include "IPlacementModeModule.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/EngineVersionComparison.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PurrBuild.h"
#include "PurrBuildRun.h"
#include "PurrConsensus.h"
#include "PurrEdits.h"
#include "PurrEditorSettings.h"
#include "PurrHints.h"
#include "PurrLocalServer.h"
#include "PurrMakeSimulated.h"
#include "PurrMessages.h"
#include "PurrModule.h"
#include "PurrObstacles.h"
#include "PurrOptimizedPlay.h"
#include "PurrPackage.h"
#include "PurrPlayerSpawner.h"
#include "PurrReload.h"
#include "PurrResume.h"
#include "PurrShared.h"
#include "PurrStyle.h"
#include "PurrTelemetry.h"
#include "PurrToolchain.h"
#include "PurrMatch.h"
#include "SPurrProfiler.h"
#include "SPurrSchedule.h"
#include "SPurrStatus.h"
#include "SPurrTravel.h"
#include "Selection.h"
#include "ToolMenus.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "Purr"

static FSimpleMulticastDelegate& PostEngineInit()
{
#if UE_VERSION_OLDER_THAN(5, 8, 0)
	return FCoreDelegates::OnPostEngineInit;
#else
	return FCoreDelegates::GetOnPostEngineInit();
#endif
}

/** Builds the match as Play is pressed, and fetches the plugin's purr as the editor opens, with its progress in the status bar. */
class FPurrEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FPurrStyle::Begin();
		FEditorDelegates::PreBeginPIE.AddRaw(this, &FPurrEditorModule::Play);
		FEditorDelegates::PostPIEStarted.AddRaw(this, &FPurrEditorModule::Played);
		FEditorDelegates::EndPIE.AddRaw(this, &FPurrEditorModule::Ended);
		FPurrPackage::Begin();
		Messages.Begin();
		UPurrMatch::Register = [](const FString& Project, const FString& Build, int32 Players, TFunction<void(const FString&)> Then)
		{
			FPurrConsensus::Register(Project, Build, Players, MoveTemp(Then));
		};
		FPurrModule::SayAt = &FPurrPlaces::Say;
		UPurrMatch::BuildLevel = [this](const FString& Level) { return Builds(Level); };
		UPurrMatch::Starting = [this](UPurrMatch& Match, bool bAlone) { Starts(Match, bAlone); };
		UPurrMatch::LocalServer = IsRunningCommandlet() ? nullptr : &LocalServer;
		FEditorDelegates::PrePIEEnded.AddRaw(this, &FPurrEditorModule::Ending);
		Edited = FCoreUObjectDelegates::OnObjectPropertyChanged.AddStatic(&FPurrObstacles::Edited);
		Reload.OnBuilt = [this] { Built(); };
		UPurrMatch::Edits = IsRunningCommandlet() ? nullptr : &Edits;
		if (!IsRunningCommandlet())
		{
			PostEngineInit().AddRaw(this, &FPurrEditorModule::Begin);
		}
		if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
		{
			Window<SPurrStatus>(LOCTEXT("Match", "Cheetah Match"), TEXT("PurrMatchWindow"));
			Window<SPurrTravel>(LOCTEXT("TimeTravel", "Cheetah Time Travel"), TEXT("PurrTimeTravelWindow"));
			Window<SPurrProfiler>(LOCTEXT("Profiler", "Cheetah Profiler"), TEXT("PurrProfilerWindow"));
			Window<SPurrSchedule>(LOCTEXT("Schedule", "Cheetah Schedule"), TEXT("PurrScheduleWindow"));
			UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FPurrEditorModule::Menus));
		}
	}

	virtual void ShutdownModule() override
	{
		FPurrStyle::End();
		FPurrPackage::End();
		PurrHints::End();
		if (IPlacementModeModule::IsAvailable())
		{
			IPlacementModeModule::Get().UnregisterPlacementCategory(Category);
		}
		Messages.End();
		UPurrMatch::Register = nullptr;
		FPurrModule::SayAt = nullptr;
		UPurrMatch::BuildLevel = nullptr;
		UPurrMatch::Starting = nullptr;
		FEditorDelegates::PrePIEEnded.RemoveAll(this);
		UPurrMatch::Edits = nullptr;
		UPurrMatch::LocalServer = nullptr;
		LocalServer.Stop();
		Edits.End();
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			for (const FName& Tab : { SPurrStatus::Tab, SPurrTravel::Tab, SPurrProfiler::Tab, SPurrSchedule::Tab })
			{
				FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(Tab);
			}
		}
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(Edited);
		FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
		USelection::SelectionChangedEvent.RemoveAll(this);
		FTSTicker::RemoveTicker(Greys);
		FEditorDelegates::PreBeginPIE.RemoveAll(this);
		FEditorDelegates::PostPIEStarted.RemoveAll(this);
		FEditorDelegates::EndPIE.RemoveAll(this);
		Reload.End();
		Shared.End();
		PostEngineInit().RemoveAll(this);
		FTSTicker::RemoveTicker(Ticker);
		if (bBegan)
		{
			FPurrToolchain::The().Stop();
		}
	}

private:
	template <typename T>
	static void Window(const FText& Name, const TCHAR* Icon)
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(T::Tab, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			return SNew(SDockTab).TabRole(NomadTab)[SNew(T)];
		})).SetDisplayName(Name).SetMenuType(ETabSpawnerMenuType::Hidden).SetIcon(FPurrStyle::Icon(Icon));
	}

	void Menus()
	{
		const FToolMenuOwnerScoped Owner(this);
		PurrMakeSimulated::Menu();
		UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar.PlayToolBar")->FindOrAddSection("PurrNet").AddDynamicEntry("MatchStatus", FNewToolMenuSectionDelegate::CreateLambda([](FToolMenuSection& Its)
		{
			Its.AddEntry(FToolMenuEntry::InitWidget("PlayOptimized", SNew(SPurrPlayButton), FText(), true, false));
			Its.AddEntry(FToolMenuEntry::InitWidget("MatchStatus", SNew(SPurrStatusButton), FText(), true, false));
		}));
		FToolMenuSection& Section = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools")->FindOrAddSection("PurrNet", LOCTEXT("PurrNet", "PurrNet"));
		const auto Opens = [&Section](const FName Entry, const FText& Name, const FText& Tip, const TCHAR* Icon, const FName Tab)
		{
			Section.AddMenuEntry(Entry, Name, Tip, FPurrStyle::Icon(Icon), FUIAction(FExecuteAction::CreateLambda([Tab] { FGlobalTabmanager::Get()->TryInvokeTab(Tab); })));
		};
		Opens("Match", LOCTEXT("Match", "Cheetah Match"), LOCTEXT("MatchTip", "Host or join a match, and see who is in it and what it sends"), TEXT("PurrMatchWindow"), SPurrStatus::Tab);
		Opens("TimeTravel",LOCTEXT("TimeTravel", "Cheetah Time Travel"), LOCTEXT("TimeTravelTip", "Pause the match, step it, go back through its last seconds and record it"), TEXT("PurrTimeTravelWindow"), SPurrTravel::Tab);
		Opens("Profiler", LOCTEXT("Profiler", "Cheetah Profiler"), LOCTEXT("ProfilerTip", "See how long each system and view of the match takes"), TEXT("PurrProfilerWindow"), SPurrProfiler::Tab);
		Opens("Schedule", LOCTEXT("Schedule", "Cheetah Schedule"), LOCTEXT("ScheduleTip", "See the order the match's systems run in each tick, and why"), TEXT("PurrScheduleWindow"), SPurrSchedule::Tab);
		Section.AddSubMenu("DedicatedServer", LOCTEXT("DedicatedServer", "Build Dedicated Server"),
			LOCTEXT("DedicatedServerTip", "Build this level's match as a server program of its own, with no Unreal in it"),
			FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
			{
				FToolMenuSection& Kinds = Menu->AddSection("Kinds");
				const auto Add = [&Kinds](const FName Name, const FText& Label, const FText& Tip, bool bPackaged, bool bLinux)
				{
					Kinds.AddMenuEntry(Name, Label, Tip, FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([bPackaged, bLinux] { Server(bPackaged, bLinux); })));
				};
				const FText Packaged = LOCTEXT("ServerPackagedTip", "Packaged games can join it"), Play = LOCTEXT("ServerPlayTip", "Play in the editor can join it");
				Add("Packaged", LOCTEXT("ServerPackaged", "For Packaged Games..."), Packaged, true, false);
				Add("Play", LOCTEXT("ServerPlay", "For Play in the Editor..."), Play, false, false);
#if !PLATFORM_LINUX
				Add("PackagedLinux", LOCTEXT("ServerPackagedLinux", "For Packaged Games, on Linux..."), Packaged, true, true);
				Add("PlayLinux", LOCTEXT("ServerPlayLinux", "For Play in the Editor, on Linux..."), Play, false, true);
#endif
			}), false, FPurrStyle::Icon(TEXT("PurrServerBuildWindow")));
	}

	static void Server(bool bPackaged, bool bLinux)
	{
		UWorld* Level = GEditor->GetEditorWorldContext().World();
		if (!FPurrBuild::IsWanted(Level))
		{
			UE_LOG(LogPurr, Error, TEXT("This level has no simulated Actor, so there's no match to build a server of. Open the level that has them."));
			return;
		}
		IDesktopPlatform* Desktop = FDesktopPlatformModule::Get();
		const bool bExe = PLATFORM_WINDOWS && !bLinux;
		TArray<FString> Picked;
		if (!Desktop || !Desktop->SaveFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr), TEXT("Build Dedicated Server"), FPaths::ProjectDir(),
			FString(FApp::GetProjectName()) + TEXT("-server") + (bExe ? TEXT(".exe") : TEXT("")), bExe ? TEXT("Program (*.exe)|*.exe") : TEXT("Program (*)|*"), EFileDialogFlags::None, Picked) || Picked.IsEmpty())
		{
			return;
		}
		const bool bBuilt = FPurrBuild::BuildServer(Level, bExe && Picked[0].EndsWith(TEXT(".exe")) ? Picked[0].LeftChop(4) : Picked[0], bPackaged, bLinux);
		FNotificationInfo Info(bBuilt ? FText::Format(LOCTEXT("ServerBuilt", "The dedicated server is {0}"), FText::FromString(Picked[0]))
			: LOCTEXT("ServerFailed", "The dedicated server didn't build. The Output Log says why."));
		Info.ExpireDuration = 8.0f;
		const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item)
		{
			Item->SetCompletionState(bBuilt ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
		}
	}

	// What's changed in the Details of a simulated Actor while it plays is changed in the match
	void Changed(UObject* Object, FPropertyChangedEvent& Event)
	{
		const FProperty* Property = Event.MemberProperty ? Event.MemberProperty : Event.Property;
		UPurrMatch* Match = Object && Property ? MatchOf(Object->GetWorld()) : nullptr;
		FString Why;
		if (Match && !Match->Change(*Object, *Property, Why) && !Why.IsEmpty())
		{
			UE_LOG(LogPurr, Warning, TEXT("Can't change %s of %s: %s."), *Property->GetName(), *Object->GetName(), *Why);
		}
	}

	static UPurrMatch* MatchOf(const UWorld* World)
	{
		return World && World->IsPlayInEditor() && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UPurrMatch>() : nullptr;
	}

	// Details show the match's settings of a selected Actor's body and wheels
	void Selected(UObject*)
	{
		for (FSelectionIterator It(GEditor->GetSelectedActorIterator()); It; ++It)
		{
			AActor* Actor = CastChecked<AActor>(*It);
			if (UPurrMatch* Match = MatchOf(Actor->GetWorld()))
			{
				Match->Inspect(*Actor);
			}
		}
	}

	// They work out what's greyed as they're filled, so they're filled again once that is otherwise: a little later, as a
	// player who joins is in no editor until their machine says so
	bool FollowGreyed(float DeltaSeconds)
	{
		const UPurrMatch* Match = MatchOf(GEditor->PlayWorld);
		const int32 Now = !Match || !Match->IsRunning() ? 0 : Match->WhyFixed().IsEmpty() ? 1 : 2;
		GreyedFor = Now == Greyed ? 0 : GreyedFor + DeltaSeconds;
		if (Now != Greyed && (Now != 2 || Greyed != 1 || GreyedFor >= 0.5f))
		{
			Greyed = Now;
			Selected(nullptr);
			FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").NotifyCustomizationModuleChanged();
		}
		return true;
	}

	// Where the viewport's handles leave a simulated Actor is changed in the match too
	void Moved(AActor* Actor)
	{
		USceneComponent* Root = Actor ? Actor->GetRootComponent() : nullptr;
		for (const FName& Name : Root ? TArray<FName>({ USceneComponent::GetRelativeLocationPropertyName(), USceneComponent::GetRelativeRotationPropertyName(), USceneComponent::GetRelativeScale3DPropertyName() }) : TArray<FName>())
		{
			FPropertyChangedEvent Event(USceneComponent::StaticClass()->FindPropertyByName(Name));
			Changed(Root, Event);
		}
	}

	void Play(bool)
	{
		FPurrMessages::Clear();
		FPurrOptimizedPlay::Begins();
		bStarted = bOfFirst = false;
		UPurrMatch::KeepSeconds = GetDefault<UPurrEditorSettings>()->KeepSeconds;
		UWorld* Level = GEditor->GetEditorWorldContext().World();
		const bool bWanted = FPurrBuild::IsWanted(Level);
		Shared.Finish();
		bFailed = bWanted && !FPurrBuild::Build(Level);
		First = bWanted && !bFailed ? Level->GetOutermost()->GetName() : FString();
		if (!First.IsEmpty())
		{
			Built();
		}
	}

	// A match that didn't build isn't played: the Message Log and the Output Log say why
	void Played(bool)
	{
		bPlaying = true;
		if (bFailed)
		{
			GEditor->RequestEndPlayMap();
			FPurrMessages::Open();
		}
		else if (!First.IsEmpty())
		{
			Follow(First);
		}
	}

	// The match of a level that the game opens in Play, as a menu does (UPurrMatch::Begin)
	bool Builds(const FString& Level)
	{
		if (bFailed || !bPlaying || Reload.IsCurrent(Level)) // Play built the one it was pressed in
		{
			return !bFailed;
		}
		Unfollow();
		const FPurrLevel Its(Level);
		if (!Its.World())
		{
			UE_LOG(LogPurr, Error, TEXT("Can't read the level %s to build its match. Save it in the editor, and press Play again."), *Level);
		}
		else if (!FPurrBuild::IsWanted(Its.World())) // It has a Level Instance, which holds none
		{
			return false;
		}
		bFailed = !Its.World() || !FPurrBuild::Build(Its.World());
		if (bFailed)
		{
			GEditor->RequestEndPlayMap();
			FPurrMessages::Open();
			return false;
		}
		Built();
		Follow(Level);
		return true;
	}

	// Where FPurrBuild::Build and FPurrReload leave Play's match
	void Built()
	{
		Edits.Built(FPaths::ProjectIntermediateDir() / TEXT("PurrSource"), FPaths::GetPath(UPurrMatch::LevelFile()));
		FPurrPlaces Places;
		Places.Renew(true);
		for (const FPurrThreadHint& Hint : Places.Hints)
		{
			FPurrMessages::Hint(Hint.Place, Hint.Says);
		}
	}

	// While its match may run, what's edited of it is followed
	void Follow(const FString& Level)
	{
		Reload.Begin(Level);
		FCoreUObjectDelegates::OnObjectPropertyChanged.AddRaw(this, &FPurrEditorModule::Changed);
		GEditor->OnActorMoved().AddRaw(this, &FPurrEditorModule::Moved);
		USelection::SelectionChangedEvent.AddRaw(this, &FPurrEditorModule::Selected);
		Greyed = 0;
		Greys = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPurrEditorModule::FollowGreyed));
	}

	// Play's first match goes on with the last Play's, where that is asked for. bAlone: it's this machine's own, in the level
	// Play was pressed in, and not one it opens or joins
	void Starts(UPurrMatch& Match, bool bAlone)
	{
		if (bStarted)
		{
			return;
		}
		const UWorld* World = Match.GetGameInstance()->GetWorld();
		bOfFirst = !First.IsEmpty() && World && UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == First;
		bStarted = true;
		if (bOfFirst && bAlone)
		{
			FPurrResume::GoOn(Match, First);
		}
	}

	void Ending(bool)
	{
		FPurrResume::Save(MatchOf(GEditor->PlayWorld), bOfFirst ? First : FString());
	}

	void Ended(bool)
	{
		bPlaying = false;
		Unfollow();
		Edits.End();
	}

	void Unfollow()
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
		GEditor->OnActorMoved().RemoveAll(this);
		USelection::SelectionChangedEvent.RemoveAll(this);
		FTSTicker::RemoveTicker(Greys);
		Reload.End();
	}

	void Begin()
	{
		Shared.Begin();
		if (FSlateApplication::IsInitialized())
		{
			PurrHints::Begin();
			IPlacementModeModule& Placed = IPlacementModeModule::Get();
			Placed.RegisterPlacementCategory(FPlacementCategoryInfo(LOCTEXT("Placed", "PurrNet Cheetah"), FSlateIcon("PurrStyle", "ClassIcon.SimulatedActor"), Category, TEXT("PMPurrNetCheetah"), 45));
			Placed.RegisterPlaceableItem(Category, MakeShared<FPlaceableItem>(static_cast<UActorFactory*>(nullptr), FAssetData(APurrPlayerSpawner::StaticClass())));
		}
		SayStarted();
		// Whoever chose a purr of their own needs no other
		if (FPurrToolchain::IsNamed())
		{
			return;
		}
		bBegan = true;
		FPurrToolchain::The().Begin();
		Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPurrEditorModule::FollowFetch), 0.2f);
	}

	static void SayStarted()
	{
		if (!FPurrTelemetry::IsOn())
		{
			return;
		}
		const TCHAR* const Section = TEXT("PurrNetCheetah");
		const TCHAR* const Told = TEXT("TelemetryNotice");
		bool bTold = false;
		if (!GConfig->GetBool(Section, Told, bTold, GEditorPerProjectIni) || !bTold)
		{
			GConfig->SetBool(Section, Told, true, GEditorPerProjectIni);
			UE_LOG(LogPurr, Display, TEXT("PurrNet Cheetah sends anonymous usage data, such as its version and how many players a match has. "
				"Turn it off in Project Settings > Plugins > PurrNet Cheetah > Privacy. What is sent: https://purrnet.dev/docs/cheetah/telemetry"));
		}
		FPurrTelemetry::Started();
	}

	bool FollowFetch(float)
	{
		using EPhase = FPurrToolchain::EPhase;
		const FPurrToolchain& Own = FPurrToolchain::The();
		const EPhase Phase = Own.GetPhase();
		if (Phase == EPhase::Fetching)
		{
			if (!Bar.IsValid())
			{
				Bar = FSlateNotificationManager::Get().StartProgressNotification(LOCTEXT("Fetching", "Downloading purr, which builds the game"), 100);
			}
			FSlateNotificationManager::Get().UpdateProgressNotification(Bar, FMath::FloorToInt32(Own.GetProgress() * 99.0f));
			return true;
		}
		if (Bar.IsValid())
		{
			FSlateNotificationManager::Get().UpdateProgressNotification(Bar, 100);
			Bar.Reset();
		}
		if (Phase == EPhase::Failed || Phase == EPhase::Missing)
		{
			UE_LOG(LogPurr, Error, TEXT("%s"), *Own.GetWords());
		}
		return false;
	}

	const FName Category = "PurrNetCheetah"; // Of Place Actors
	FTSTicker::FDelegateHandle Ticker, Greys;
	FDelegateHandle Edited;
	int32 Greyed = 0; // As FollowGreyed last found it
	float GreyedFor = 0; // Seconds it has been otherwise since
	FProgressNotificationHandle Bar;
	bool bBegan = false;
	bool bFailed = false;
	bool bPlaying = false;
	bool bStarted = false; // Play's first match has...
	bool bOfFirst = false; // ...and the one that runs is First's
	FString First; // The level Play was pressed in, whose match it built
	FPurrMessages Messages;
	FPurrReload Reload;
	FPurrEdits Edits;
	FPurrLocalServer LocalServer;
	FPurrShared Shared;
};

IMPLEMENT_MODULE(FPurrEditorModule, PurrEditor)

#undef LOCTEXT_NAMESPACE
