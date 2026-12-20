#include "K2Node_MatchEvent.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CustomEvent.h"
#include "GraphEditorSettings.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "KismetCompiler.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const FName UK2Node_MatchEvent::PN_Event = TEXT("Event");

FString UK2Node_MatchEvent::EventName() const
{
	return Hears == EMatchHeard::PlayerJoined ? FString(TEXT("PlayerJoined")) : Hears == EMatchHeard::PlayerLeft ? FString(TEXT("PlayerLeft")) : GetNameSafe(Event);
}

FName UK2Node_MatchEvent::MethodName() const
{
	return *FString::Printf(TEXT("On%s_%08x"), *EventName(), NodeGuid.A ^ NodeGuid.B ^ NodeGuid.C ^ NodeGuid.D);
}

void UK2Node_MatchEvent::AllocateDefaultPins()
{
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then);
	if (UScriptStruct* Says = Hears == EMatchHeard::Event ? Event.Get() : FPlayerID::StaticStruct())
	{
		CreatePin(EGPD_Output, S::PC_Struct, Says, Hears == EMatchHeard::Event ? PN_Event : FName(TEXT("Player")));
	}
	Super::AllocateDefaultPins();
}

FText UK2Node_MatchEvent::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const FText Name = FText::FromString(FName::NameToDisplayString(EventName(), false));
	return FText::Format(bLocal ? LOCTEXT("HeardHere", "On {0} (Local)") : LOCTEXT("HeardInMatch", "On {0} (Simulated)"), Name);
}

FText UK2Node_MatchEvent::GetTooltipText() const
{
	return bLocal ? LOCTEXT("HeardHereTip", "Runs on this machine when the match says the event: for a sound, an effect or the HUD. It changes nothing in the match.")
		: LOCTEXT("HeardInMatchTip", "Runs in the match when the event is sent, the same on every machine.");
}

FLinearColor UK2Node_MatchEvent::GetNodeTitleColor() const
{
	return GetDefault<UGraphEditorSettings>()->EventNodeTitleColor;
}

FSlateIcon UK2Node_MatchEvent::GetIconAndTint(FLinearColor& OutColor) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.Event_16x");
}

bool UK2Node_MatchEvent::IsCompatibleWithGraph(const UEdGraph* Graph) const
{
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	return Blueprint && Purr::IsSimulated(Blueprint->ParentClass)
		&& Graph->GetSchema()->GetGraphType(Graph) == GT_Ubergraph && Super::IsCompatibleWithGraph(Graph);
}

bool UK2Node_MatchEvent::HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const
{
	if (Event && OptionalOutput)
	{
		OptionalOutput->AddUnique(Event);
	}
	return Event || Super::HasExternalDependencies(OptionalOutput);
}

void UK2Node_MatchEvent::ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const
{
	Super::ValidateNodeDuringCompilation(MessageLog);
	if (Hears == EMatchHeard::Event && !Event)
	{
		MessageLog.Error(*LOCTEXT("NoEvent", "@@ has lost its event: the C++ USTRUCT was renamed or removed. Delete the node, and add the one for the event it should hear.").ToString(), this);
	}
}

void UK2Node_MatchEvent::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	UEdGraphPin* Says = Pins.Num() > 1 ? Pins[1] : nullptr;
	if (!bLocal || !Says) // The match's to run, never Unreal's
	{
		BreakAllNodeLinks();
		return;
	}
	const UK2Node_MatchEvent* Drawn = Cast<UK2Node_MatchEvent>(CompilerContext.MessageLog.FindSourceObject(this));
	UK2Node_CustomEvent* Heard = CompilerContext.SpawnIntermediateNode<UK2Node_CustomEvent>(this, SourceGraph);
	Heard->CustomFunctionName = (Drawn ? Drawn : this)->MethodName();
	Heard->bInternalEvent = true;
	Heard->AllocateDefaultPins();
	UEdGraphPin* Given = Heard->CreateUserDefinedPin(Says->PinName, Says->PinType, EGPD_Output, false);
	CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Then), *Heard->FindPinChecked(S::PN_Then));
	CompilerContext.MovePinLinksToIntermediate(*Says, *Given);
	BreakAllNodeLinks();
}

FText UK2Node_MatchEvent::GetMenuCategory() const
{
	return LOCTEXT("EventCategory", "Cheetah|Events");
}

FBlueprintNodeSignature UK2Node_MatchEvent::GetSignature() const
{
	FBlueprintNodeSignature Signature = Super::GetSignature();
	Signature.AddNamedValue(TEXT("Hears"), EventName());
	Signature.AddNamedValue(TEXT("Local"), bLocal ? TEXT("1") : TEXT("0"));
	return Signature;
}

void UK2Node_MatchEvent::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	if (!ActionRegistrar.IsOpenForRegistration(GetClass()))
	{
		return;
	}
	auto Add = [&](EMatchHeard Heard, UScriptStruct* Struct, bool bHere)
	{
		UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(GetClass());
		Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda([Heard, bHere, Of = TWeakObjectPtr<UScriptStruct>(Struct)](UEdGraphNode* Node, bool)
		{
			UK2Node_MatchEvent* New = CastChecked<UK2Node_MatchEvent>(Node);
			New->Hears = Heard;
			New->Event = Of.Get();
			New->bLocal = bHere;
		});
		ActionRegistrar.AddBlueprintAction(GetClass(), Spawner);
	};
	// The match's own are events of ASimulatedActor
	Add(EMatchHeard::PlayerJoined, nullptr, true);
	Add(EMatchHeard::PlayerLeft, nullptr, true);
	for (TObjectIterator<UScriptStruct> It; It; ++It)
	{
		if (*It != FMatchEvent::StaticStruct() && It->IsChildOf(FMatchEvent::StaticStruct()) && S::IsAllowableBlueprintVariableType(*It))
		{
			Add(EMatchHeard::Event, *It, false);
			Add(EMatchHeard::Event, *It, true);
		}
	}
}

#undef LOCTEXT_NAMESPACE
