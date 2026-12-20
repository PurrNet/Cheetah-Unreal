#include "Framework/Application/SlateApplication.h"
#include "Framework/Commands/Commands.h"
#include "Framework/Commands/UICommandList.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformProcess.h"
#include "Interfaces/IProjectManager.h"
#include "LevelEditor.h"
#include "Misc/MessageDialog.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ProjectDescriptor.h"
#include "PurrNetStyle.h"
#include "SPurrNetPackages.h"
#include "SourceCodeNavigation.h"
#include "ToolMenus.h"
#include "UnrealEdMisc.h"
#include "Widgets/Docking/SDockTab.h"

#define LOCTEXT_NAMESPACE "PurrNet"

namespace
{
	const FName Tab = "PurrNetPackages";
}

class FPurrNetCommands : public TCommands<FPurrNetCommands>
{
public:
	FPurrNetCommands() : TCommands("PurrNet", LOCTEXT("PurrNet", "PurrNet"), NAME_None, "PurrNetStyle") {}

	virtual void RegisterCommands() override
	{
		UI_COMMAND(Packages, "PurrNet Packages", "Install and update PurrNet's packages", EUserInterfaceActionType::Button,
			FInputChord(EKeys::P, EModifierKey::Control | EModifierKey::Shift | EModifierKey::Alt));
	}

	TSharedPtr<FUICommandInfo> Packages;
};

/** Tools > PurrNet, and the window it opens. */
class FPurrNetEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		const FString Plugins = FPaths::ConvertRelativePathToFull(FPaths::ProjectPluginsDir());
		FPurrNetCatalog(Plugins).CleanOld();
		if (IsRunningCommandlet() || !FSlateApplication::IsInitialized())
		{
			return;
		}
		Model = MakeShared<FPurrNetPackages>(Plugins);
		Model->Done.AddRaw(this, &FPurrNetEditorModule::Done);
		FPurrNetStyle::Begin();
		FPurrNetCommands::Register();
		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(Tab, FOnSpawnTab::CreateRaw(this, &FPurrNetEditorModule::Spawn))
			.SetDisplayName(LOCTEXT("Packages", "PurrNet Packages")).SetMenuType(ETabSpawnerMenuType::Hidden).SetIcon(FSlateIcon("PurrNetStyle", "PurrNet.Logo.Small"));
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FPurrNetEditorModule::Menus));
	}

	virtual void ShutdownModule() override
	{
		if (!Model)
		{
			return;
		}
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
		if (FSlateApplication::IsInitialized())
		{
			FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(Tab);
		}
		FPurrNetCommands::Unregister();
		FPurrNetStyle::End();
		Model.Reset();
	}

private:
	void Menus()
	{
		const FToolMenuOwnerScoped Owner(this);
		const TSharedRef<FUICommandList> Actions = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor").GetGlobalLevelEditorActions();
		Actions->MapAction(FPurrNetCommands::Get().Packages, FExecuteAction::CreateLambda([] { FGlobalTabmanager::Get()->TryInvokeTab(Tab); }));
		FToolMenuSection& Tools = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Tools")->FindOrAddSection("PurrNet", LOCTEXT("PurrNet", "PurrNet"));
		Tools.AddSubMenu("PurrNet", LOCTEXT("PurrNet", "PurrNet"), FText(), FNewToolMenuDelegate::CreateLambda([this, Actions](UToolMenu* Menu)
		{
			FToolMenuSection& Section = Menu->AddSection("PurrNet");
			Section.AddMenuEntryWithCommandList(FPurrNetCommands::Get().Packages, Actions);
			Section.AddMenuEntry("Key", LOCTEXT("Key", "Paste API Key"), LOCTEXT("KeyTip", "Sign in with the API key from your purrnet.dev profile"), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([this]
				{
					FGlobalTabmanager::Get()->TryInvokeTab(Tab);
					if (const TSharedPtr<SPurrNetPackages> Open = Window.Pin())
					{
						Open->AskKey(true);
					}
				})));
			Section.AddMenuEntry("Studios", LOCTEXT("Studios", "PurrNet for Studios"), FText(), FSlateIcon(),
				FUIAction(FExecuteAction::CreateLambda([] { FPlatformProcess::LaunchURL(TEXT("https://purrnet.dev/studios"), nullptr, nullptr); })));
		}), false, FSlateIcon("PurrNetStyle", "PurrNet.Logo.Small"));
	}

	TSharedRef<SDockTab> Spawn(const FSpawnTabArgs&)
	{
		const TSharedRef<SPurrNetPackages> Own = SNew(SPurrNetPackages, Model.ToSharedRef());
		Window = Own;
		Model->Refresh();
		return SNew(SDockTab).TabRole(NomadTab)[Own];
	}

	// Unreal loads plugins, and compiles those it has no build of, as it opens
	void Done(const TArray<FPurrNetPackage>& Packages, bool bRemoved)
	{
		FString Names;
		bool bSave = false;
		for (const FPurrNetPackage& One : Packages)
		{
			Names += (Names.IsEmpty() ? TEXT("") : TEXT(", ")) + One.Name;
			// A project that names a plugin it hasn't doesn't open, and one it turned off isn't loaded
			const FProjectDescriptor* Project = IProjectManager::Get().GetCurrentProject();
			const FPluginReferenceDescriptor* Named = Project ? Project->Plugins.FindByPredicate([&One](const FPluginReferenceDescriptor& Each) { return Each.Name == One.Folder; }) : nullptr;
			FText Why;
			if (Named && Named->bEnabled == bRemoved)
			{
				bSave |= IProjectManager::Get().SetPluginEnabled(One.Folder, !bRemoved, Why);
			}
		}
		FText Why;
		if (bSave && !IProjectManager::Get().SaveCurrentProjectToDisk(Why))
		{
			FMessageDialog::Open(EAppMsgType::Ok, Why);
		}
		const FText Said = FText::FromString(Names);
		if (!bRemoved && !FSourceCodeNavigation::IsCompilerAvailable())
		{
			FMessageDialog::Open(EAppMsgType::Ok, FText::Format(LOCTEXT("Compiler", "{0}: installed. Unreal compiles it as the project opens, and this machine has no C++ compiler Unreal can use. "
				"Install {1}, then open the project again."), Said, FSourceCodeNavigation::GetSuggestedSourceCodeIDE()));
			return;
		}
		const FText Ask = FText::Format(bRemoved ? LOCTEXT("Removed", "{0}: removed. Restart Unreal now to finish?")
			: LOCTEXT("Installed", "{0}: installed. Restart Unreal now to finish? If it asks to rebuild missing modules, press Yes."), Said);
		if (FMessageDialog::Open(EAppMsgType::YesNo, EAppReturnType::No, Ask, LOCTEXT("Restart", "Restart Unreal")) == EAppReturnType::Yes)
		{
			FUnrealEdMisc::Get().RestartEditor(true);
		}
	}

	TSharedPtr<FPurrNetPackages> Model;
	TWeakPtr<SPurrNetPackages> Window;
};

IMPLEMENT_MODULE(FPurrNetEditorModule, PurrNetEditor)

#undef LOCTEXT_NAMESPACE
