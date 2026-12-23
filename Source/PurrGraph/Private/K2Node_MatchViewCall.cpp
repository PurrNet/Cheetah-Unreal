#include "K2Node_MatchViewCall.h"

#include "AfterEvent.h"
#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "GraphEditorSettings.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "KismetCompiler.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const UK2Node_Event* UK2Node_MatchViewCall::GetViewCall() const
{
	return Purr::EventBefore(this);
}

const UK2Node_MatchViewCall* UK2Node_MatchViewCall::Of(const UEdGraphNode* Event)
{
	return Cast<UK2Node_MatchViewCall>(Purr::NodeAfter(Event));
}

// A struct of values: its text or its containers are an event's to carry
static bool TakesStruct(const UScriptStruct* Struct)
{
	if (Purr::IsMath(Struct)) return true;
	if (!Struct) return false;
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		const FStructProperty* Inner = CastField<FStructProperty>(*It);
		if (Inner ? !TakesStruct(Inner->Struct) : !Purr::IsSent(**It) || It->IsA<FStrProperty>() || It->IsA<FNameProperty>() || It->IsA<FArrayProperty>()) return false;
	}
	return true;
}

// What compiler/unreal/lower.c's view_call_carries does
bool UK2Node_MatchViewCall::Takes(const FEdGraphPinType& Type)
{
	const FName Kind = Type.PinCategory;
	const UObject* Of = Type.PinSubCategoryObject.Get();
	return !Type.IsContainer() && (Kind == S::PC_Struct ? TakesStruct(Cast<UScriptStruct>(Of)) : Kind == S::PC_Object ? Purr::IsSimulated(Cast<UClass>(Of)) || Purr::IsAsset(Cast<UClass>(Of))
		: Kind == S::PC_Boolean || Kind == S::PC_Int || Kind == S::PC_Int64 || Kind == S::PC_Real || Kind == S::PC_Float || Kind == S::PC_Double
		|| Kind == S::PC_String || Kind == S::PC_Name || Kind == S::PC_Byte || Kind == S::PC_Enum);
}

void UK2Node_MatchViewCall::AllocateDefaultPins()
{
	CreatePin(EGPD_Input, S::PC_Exec, S::PN_Execute);
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then)->PinFriendlyName = LOCTEXT("OnEachMachine", "On each machine");
	Super::AllocateDefaultPins();
}

FText UK2Node_MatchViewCall::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return bVerified && TitleType != ENodeTitleType::MenuTitle ? LOCTEXT("VerifiedViewCall", "Match View Call (Verified)") : LOCTEXT("ViewCall", "Match View Call");
}

FText UK2Node_MatchViewCall::GetTooltipText() const
{
	return LOCTEXT("ViewCallTip", "Right after a Custom Event or an interface's event, makes it a view call: a simulated graph calls the event, and the nodes after this one run on each machine, once. Sounds, effects and what else is only seen go here.");
}

FText UK2Node_MatchViewCall::GetKeywords() const
{
	return LOCTEXT("ViewCallKeywords", "purr rpc multicast sound effect particle cosmetic play");
}

FLinearColor UK2Node_MatchViewCall::GetNodeTitleColor() const
{
	return GetDefault<UGraphEditorSettings>()->EventNodeTitleColor;
}

FSlateIcon UK2Node_MatchViewCall::GetIconAndTint(FLinearColor& OutColor) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.CustomEvent_16x");
}

bool UK2Node_MatchViewCall::IsCompatibleWithGraph(const UEdGraph* Graph) const
{
	return Purr::IsEventGraph(Graph) && Super::IsCompatibleWithGraph(Graph);
}

void UK2Node_MatchViewCall::EarlyValidation(FCompilerResultsLog& MessageLog) const
{
	Super::EarlyValidation(MessageLog);
	const UK2Node_Event* Event = GetViewCall();
	if (!Event)
	{
		const UEdGraphPin* Pin = FindPin(S::PN_Execute);
		if (Pin && Pin->LinkedTo.Num())
		{
			MessageLog.Error(*LOCTEXT("ViewCallNotAfterEvent", "@@ makes the Custom Event it's wired to a view call. Wire it right after one Custom Event or an interface's event, with nothing between.").ToString(), this);
		}
		return;
	}
	if (Event->FunctionFlags & FUNC_Net)
	{
		MessageLog.Error(*LOCTEXT("ViewCallReplicates", "The match runs @@ on every machine by itself. Set its Replicates to Not Replicated.").ToString(), Event);
	}
	for (const UEdGraphPin* Pin : Event->Pins)
	{
		if (Pin->Direction == EGPD_Output && Pin->PinType.PinCategory != S::PC_Exec && Pin->PinType.PinCategory != S::PC_Delegate && !Pin->ParentPin && !Takes(Pin->PinType))
		{
			MessageLog.Error(*FText::Format(LOCTEXT("ViewCallCantTake", "A view call can't take '{0}', {1}: @@ takes numbers, booleans, enums, text, vectors, rotators, colors, players, simulated Actors and structs of those but text. For more, send an event, and hear it with its Match Event (Local) node."),
				Pin->GetDisplayName(), S::TypeToText(Pin->PinType)).ToString(), Event);
		}
	}
}

// The event as Unreal runs it is what comes after: the match calls it on each machine, and this machine's own graphs do so at once
void UK2Node_MatchViewCall::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	if (const UK2Node_Event* Event = GetViewCall())
	{
		UEdGraphPin* Then = Event->FindPinChecked(S::PN_Then);
		Then->BreakAllPinLinks();
		CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Then), *Then);
	}
	BreakAllNodeLinks();
}

void UK2Node_MatchViewCall::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	if (ActionRegistrar.IsOpenForRegistration(GetClass()))
	{
		ActionRegistrar.AddBlueprintAction(GetClass(), UBlueprintNodeSpawner::Create(GetClass()));
	}
}

FText UK2Node_MatchViewCall::GetMenuCategory() const
{
	return LOCTEXT("ViewCallCategory", "Cheetah|Events");
}

#undef LOCTEXT_NAMESPACE
