#include "PurrMessages.h"

#include "Async/Async.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "IMessageLogListing.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"
#include "MessageLogInitializationOptions.h"
#include "MessageLogModule.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PurrModule.h"
#include "PurrPlaces.h"
#include "PurrSaid.h"
#include "SourceCodeNavigation.h"
#include "Subsystems/AssetEditorSubsystem.h"

#define LOCTEXT_NAMESPACE "Purr"

const UEdGraphNode* FPurrMessages::Of = nullptr;
const FPurrSaid* FPurrMessages::Said = nullptr;

namespace
{
	const FName Name("PurrNetCheetah");

	TSharedRef<IMessageToken> LinkTo(const UEdGraphNode* Node)
	{
		return FActionToken::Create(FText::Format(LOCTEXT("Node", "{0}: {1}"), FText::FromString(GetNameSafe(FBlueprintEditorUtils::FindBlueprintForNode(Node))), Node->GetNodeTitle(ENodeTitleType::ListView)),
			LOCTEXT("NodeTip", "Show the node"), FOnActionTokenExecuted::CreateLambda([Its = TWeakObjectPtr<const UEdGraphNode>(Node)]
			{
				if (const UEdGraphNode* There = Its.Get())
				{
					FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(There);
				}
			}));
	}

	TSharedRef<IMessageToken> LinkTo(const FString& File, int32 Line, int32 Column)
	{
		FString Package;
		if (FPackageName::IsPackageFilename(File) && FPackageName::TryConvertFilenameToLongPackageName(File, Package)) // A level or a Blueprint, which has no lines
		{
			return FActionToken::Create(FText::FromString(FPaths::GetBaseFilename(File)), FText::FromString(Package),
				FOnActionTokenExecuted::CreateLambda([Package] { GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Package); }));
		}
		return FActionToken::Create(FText::FromString(FString::Printf(TEXT("%s:%d"), *FPaths::GetCleanFilename(File), Line)), FText::FromString(File),
			FOnActionTokenExecuted::CreateLambda([File, Line, Column] { FSourceCodeNavigation::OpenSourceFile(File, Line, Column); }));
	}
}

void FPurrMessages::Begin()
{
	if (IsRunningCommandlet() || !FSlateApplication::IsInitialized())
	{
		return;
	}
	FMessageLogInitializationOptions Options;
	Options.bShowFilters = true;
	Options.bAllowClear = true;
	FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog").RegisterLogListing(Name, LOCTEXT("Messages", "PurrNet Cheetah"), Options);
	GLog->AddOutputDevice(this);
}

void FPurrMessages::End()
{
	GLog->RemoveOutputDevice(this);
	if (Page())
	{
		FModuleManager::GetModuleChecked<FMessageLogModule>("MessageLog").UnregisterLogListing(Name);
	}
}

TSharedPtr<IMessageLogListing> FPurrMessages::Page()
{
	FMessageLogModule* Module = FModuleManager::GetModulePtr<FMessageLogModule>("MessageLog");
	return Module && Module->IsRegisteredLogListing(Name) ? Module->GetLogListing(Name).ToSharedPtr() : nullptr;
}

void FPurrMessages::Clear()
{
	if (const TSharedPtr<IMessageLogListing> Its = Page())
	{
		Its->ClearMessages();
	}
}

void FPurrMessages::Open()
{
	const TSharedPtr<IMessageLogListing> Its = Page();
	if (Its && Its->NumMessages(EMessageSeverity::Error))
	{
		Its->Open();
	}
}

void FPurrMessages::Notify(const FText& What)
{
	if (const TSharedPtr<IMessageLogListing> Its = Page())
	{
		Its->NotifyIfAnyMessages(What, EMessageSeverity::Error, false);
	}
}

void FPurrMessages::Hint(const FPurrPlace& Place, const FString& Says)
{
	if (const TSharedPtr<IMessageLogListing> Its = Page())
	{
		const TSharedRef<FTokenizedMessage> Message = FTokenizedMessage::Create(EMessageSeverity::Info);
		Message->AddToken(FActionToken::Create(FText::FromString(Place.ToString()), FText::FromString(Place.File), FOnActionTokenExecuted::CreateLambda([Place] { Place.Open(); })));
		Message->AddToken(FTextToken::Create(FText::FromString(Says)));
		Its->AddMessage(Message, false);
	}
}

void FPurrMessages::Serialize(const TCHAR* Text, ELogVerbosity::Type Verbosity, const FName& Category)
{
	Verbosity = ELogVerbosity::Type(Verbosity & ELogVerbosity::VerbosityMask);
	if (Category != LogPurr.GetCategoryName() || Verbosity > ELogVerbosity::Warning)
	{
		return;
	}
	const TSharedRef<FTokenizedMessage> Message = FTokenizedMessage::Create(Verbosity == ELogVerbosity::Warning ? EMessageSeverity::Warning : EMessageSeverity::Error);
	FString Says = Text;
	if (!IsInGameThread()) // The page is the editor's own thread's, and so is what a line is of
	{
		Message->AddToken(FTextToken::Create(FText::FromString(Says)));
		AsyncTask(ENamedThreads::GameThread, [Message] { Add(Message); });
		return;
	}
	if (Of)
	{
		Message->AddToken(LinkTo(Of));
		Says.Split(TEXT("': "), nullptr, &Says); // BP_Hero, EventGraph, node 'Destroy Actor': ...
	}
	else if (Said)
	{
		if (!Said->File.IsEmpty())
		{
			Message->AddToken(LinkTo(Said->File, FMath::Max(Said->Line, 1), Said->Column));
		}
		Says = Said->ToString();
	}
	Message->AddToken(FTextToken::Create(FText::FromString(Says)));
	Add(Message);
}

void FPurrMessages::Add(const TSharedRef<FTokenizedMessage>& Message)
{
	if (const TSharedPtr<IMessageLogListing> Its = Page())
	{
		Its->AddMessage(Message, false); // The Output Log has it
	}
}

#undef LOCTEXT_NAMESPACE
