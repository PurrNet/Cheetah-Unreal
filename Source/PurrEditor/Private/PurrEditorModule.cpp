#include "Containers/Ticker.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IDesktopPlatform.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PurrBuild.h"
#include "PurrBuildRun.h"
#include "PurrConsensus.h"
#include "PurrEditorSettings.h"
#include "PurrModule.h"
#include "PurrPackage.h"
#include "PurrReload.h"
#include "PurrShared.h"
#include "PurrToolchain.h"
#include "PurrMatch.h"
#include "SPurrProfiler.h"
#include "SPurrSchedule.h"
#include "SPurrStatus.h"
#include "SPurrTravel.h"
#include "ToolMenus.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "Purr"

/** Builds the match as Play is pressed, and fetches the plugin's purr as the editor opens, with its progress in the status bar. */
class FPurrEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FEditorDelegates::PreBeginPIE.AddRaw(this, &FPurrEditorModule::Play);
		FEditorDelegates::PostPIEStarted.AddRaw(this, &FPurrEditorModule::Played);
		FEditorDelegates::EndPIE.AddRaw(this, &FPurrEditorModule::Ended);
		FPurrPackage::Begin();
		UPurrMatch::Register = [](const FString& Project, const FString& Build, int32 Players, TFunction<void(const FString&)> Then)
		{
			FPurrConsensus::Register(Project, Build, Players, FString(), FString(), MoveTemp(Then));
		};
		UPurrMatch::BuildLevel = [this](const FString& Level) { return Builds(Level); };
		if (!IsRunningCommandlet())
		{
			FCoreDelegates::GetOnPostEngineInit().AddRaw(this, &FPurrEditorModule::Begin);
		}
		if (!IsRunningCommandlet() && FSlateApplication::IsInitialized())
		{
			Window<SPurrStatus>(LOCTEXT("Match", "Cheetah Match"));
			Window<SPurrTravel>(LOCTEXT("TimeTravel", "Cheetah Time Travel"));
			Window<SPurrProfiler>(LOCTEXT("Profiler", "Cheetah Profiler"));
			Window<SPurrSchedule>(LOCTEXT("Schedule", "Cheetah Schedule"));
			UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FPurrEditorModule::Menus));
		}
	}

	virtual void ShutdownModule() override
	{
		FPurrPackage::End();
		UPurrMatch::Register = nullptr;
		UPurrMatch::BuildLevel = nullptr;
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			for (const FName& Tab : { SPurrStatus::Tab, SPurrTravel::Tab, SPurrProfiler::Tab, SPurrSchedule::Tab })
			{
				FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(Tab);
			}
		}
		FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
		FEditorDelegates::PreBeginPIE.RemoveAll(this);
		FEditorDelegates::PostPIEStarted.RemoveAll(this);
		FEditorDelegates::EndPIE.RemoveAll(this);
		Reload.End();
		Shared.End();
		FCoreDelegates::GetOnPostEngineInit().RemoveAll(this);
		FTSTicker::RemoveTicker(Ticker);
		if (bBegan)
		{
			FPurrToolchain::The().Stop();
		}
	}

private:
	template <typename T>
	static void Window(const FText& Name)
	{
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(T::Tab, FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
		{
			return SNew(SDockTab).TabRole(NomadTab)[SNew(T)];
		})).SetDisplayName(Name).SetMenuType(ETabSpawnerMenuType::Hidden);
	}

	void Menus()
	{
		const FToolMenuOwnerScoped Owner(this);
		FToolMenuSection& Section = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools")->FindOrAddSection("PurrNet", LOCTEXT("PurrNet", "PurrNet"));
		const auto Opens = [&Section](const FName Entry, const FText& Name, const FText& Tip, const FName Icon, const FName Tab)
		{
			Section.AddMenuEntry(Entry, Name, Tip, FSlateIcon(FAppStyle::GetAppStyleSetName(), Icon), FUIAction(FExecuteAction::CreateLambda([Tab] { FGlobalTabmanager::Get()->TryInvokeTab(Tab); })));
		};
		Opens("Match", LOCTEXT("Match", "Cheetah Match"), LOCTEXT("MatchTip", "Host or join a match, and see who is in it and what it sends"), "Icons.Info", SPurrStatus::Tab);
		Opens("TimeTravel",LOCTEXT("TimeTravel", "Cheetah Time Travel"), LOCTEXT("TimeTravelTip", "Pause the match, step it, go back through its last seconds and record it"), "Icons.Recent", SPurrTravel::Tab);
		Opens("Profiler", LOCTEXT("Profiler", "Cheetah Profiler"), LOCTEXT("ProfilerTip", "See how long each system and view of the match takes"), "AssetEditor.ToggleStats", SPurrProfiler::Tab);
		Opens("Schedule", LOCTEXT("Schedule", "Cheetah Schedule"), LOCTEXT("ScheduleTip", "See the order the match's systems run in each tick, and why"), "Icons.BulletPoint", SPurrSchedule::Tab);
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
			}));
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
		const UWorld* World = Object && Property ? Object->GetWorld() : nullptr;
		UPurrMatch* Match = World && World->IsPlayInEditor() && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UPurrMatch>() : nullptr;
		FString Why;
		if (Match && !Match->Change(*Object, *Property, Why) && !Why.IsEmpty())
		{
			UE_LOG(LogPurr, Warning, TEXT("Can't change %s of %s: %s."), *Property->GetName(), *Object->GetName(), *Why);
		}
	}

	// ...and where the viewport's handles leave one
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
		UPurrMatch::KeepSeconds = GetDefault<UPurrEditorSettings>()->KeepSeconds;
		UWorld* Level = GEditor->GetEditorWorldContext().World();
		const bool bWanted = FPurrBuild::IsWanted(Level);
		Shared.Finish();
		bFailed = bWanted && !FPurrBuild::Build(Level);
		First = bWanted && !bFailed ? Level->GetOutermost()->GetName() : FString();
	}

	// A match that didn't build isn't played: the Output Log says why
	void Played(bool)
	{
		bPlaying = true;
		if (bFailed)
		{
			GEditor->RequestEndPlayMap();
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
		bFailed = !Its.World() || !FPurrBuild::Build(Its.World());
		if (bFailed)
		{
			GEditor->RequestEndPlayMap();
			return false;
		}
		Follow(Level);
		return true;
	}

	// While its match may run, what's edited of it is followed
	void Follow(const FString& Level)
	{
		Reload.Begin(Level);
		FCoreUObjectDelegates::OnObjectPropertyChanged.AddRaw(this, &FPurrEditorModule::Changed);
		GEditor->OnActorMoved().AddRaw(this, &FPurrEditorModule::Moved);
	}

	void Ended(bool)
	{
		bPlaying = false;
		Unfollow();
	}

	void Unfollow()
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
		GEditor->OnActorMoved().RemoveAll(this);
		Reload.End();
	}

	void Begin()
	{
		Shared.Begin();
		// Whoever chose a purr of their own needs no other
		if (!GetDefault<UPurrEditorSettings>()->PurrPath.FilePath.IsEmpty() || !FPlatformMisc::GetEnvironmentVariable(TEXT("PURR")).IsEmpty())
		{
			return;
		}
		bBegan = true;
		FPurrToolchain::The().Begin();
		Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FPurrEditorModule::FollowFetch), 0.2f);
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

	FTSTicker::FDelegateHandle Ticker;
	FProgressNotificationHandle Bar;
	bool bBegan = false;
	bool bFailed = false;
	bool bPlaying = false;
	FString First; // The level Play was pressed in, whose match it built
	FPurrReload Reload;
	FPurrShared Shared;
};

IMPLEMENT_MODULE(FPurrEditorModule, PurrEditor)

#undef LOCTEXT_NAMESPACE
