#include "K2Node_StateMachine.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "KismetCompiler.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const FName UK2Node_StateMachine::PN_State = TEXT("State");

TArray<FString> UK2Node_StateMachine::States() const
{
	TArray<FString> All;
	if (!Enum)
	{
		return All;
	}
	const int32 Count = Enum->ContainsExistingMax() ? Enum->NumEnums() - 1 : Enum->NumEnums();
	for (int32 i = 0; i < Count; i++)
	{
		if (!Enum->HasMetaData(TEXT("Hidden"), i))
		{
			All.Add(Enum->GetNameStringByIndex(i));
		}
	}
	return All;
}

UEdGraphPin* UK2Node_StateMachine::PartPin(const FString& State, const TCHAR* Part) const
{
	if ((!bEnters && FCString::Strcmp(Part, TEXT("Enter")) == 0) || (!bExits && FCString::Strcmp(Part, TEXT("Exit")) == 0))
	{
		return nullptr;
	}
	UEdGraphPin* Pin = FindPin(FName(FString::Printf(TEXT("%s_%s"), Part, *State)), EGPD_Output);
	return Pin && !Pin->bOrphanedPin ? Pin : nullptr; // One kept for its wires after its part went is no state's
}

void UK2Node_StateMachine::AllocateDefaultPins()
{
	CreatePin(EGPD_Input, S::PC_Exec, S::PN_Execute);
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then);
	UEdGraphPin* State = Enum ? CreatePin(EGPD_Input, S::PC_Byte, Enum.Get(), PN_State) : CreatePin(EGPD_Input, S::PC_Wildcard, PN_State);
	State->PinToolTip = TEXT("A Get of one of the Blueprint's own variables of a C++ enum: the state. Set the variable to change state.");
	for (const FString& Name : States())
	{
		const FText Shown = Enum->GetDisplayNameTextByIndex(Enum->GetIndexByNameString(Name));
		auto Part = [&](const TCHAR* Kind, const FText& Friendly, const TCHAR* Tip)
		{
			UEdGraphPin* Pin = CreatePin(EGPD_Output, S::PC_Exec, FName(FString::Printf(TEXT("%s_%s"), Kind, *Name)));
			Pin->PinFriendlyName = Friendly;
			Pin->PinToolTip = Tip;
		};
		if (bEnters)
		{
			Part(TEXT("Enter"), FText::Format(LOCTEXT("StateEnter", "{0} Enter"), Shown), TEXT("Runs once, when the machine enters this state."));
		}
		Part(TEXT("Simulate"), Shown, TEXT("Runs each time the node runs while the machine is in this state."));
		if (bExits)
		{
			Part(TEXT("Exit"), FText::Format(LOCTEXT("StateExit", "{0} Exit"), Shown), TEXT("Runs once, when the machine leaves this state."));
		}
	}
	Super::AllocateDefaultPins();
}

FText UK2Node_StateMachine::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (TitleType == ENodeTitleType::MenuTitle) return LOCTEXT("StateMachineMenu", "State Machine");
	return FText::Format(LOCTEXT("StateMachineTitle", "State Machine: {0}"), FText::FromName(MachineName));
}

FText UK2Node_StateMachine::GetTooltipText() const
{
	return LOCTEXT("StateMachineTip", "Runs the state the State variable holds. Set the variable to change state: the next run calls the old state's Exit, the new one's Enter, then its pin. Enter and Exit pins are ticks in Details.");
}

FText UK2Node_StateMachine::GetKeywords() const
{
	return LOCTEXT("StateMachineKeywords", "purr fsm state machine enter exit");
}

FSlateIcon UK2Node_StateMachine::GetIconAndTint(FLinearColor& OutColor) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.Switch_16x");
}

bool UK2Node_StateMachine::IsCompatibleWithGraph(const UEdGraph* Graph) const
{
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	const EGraphType Type = Graph->GetSchema()->GetGraphType(Graph);
	return Blueprint && Purr::IsSimulated(Blueprint->ParentClass) && (Type == GT_Ubergraph || Type == GT_Function) && Super::IsCompatibleWithGraph(Graph);
}

void UK2Node_StateMachine::NotifyPinConnectionListChanged(UEdGraphPin* Pin)
{
	Super::NotifyPinConnectionListChanged(Pin);
	// Unwired, it keeps its enum and the wires of its states: another enum is picked in Details
	if (Pin->PinName != PN_State || Pin->bOrphanedPin || Pin->LinkedTo.IsEmpty())
	{
		return;
	}
	UEnum* Wired = Cast<UEnum>(Pin->LinkedTo[0]->PinType.PinSubCategoryObject.Get());
	if (Wired && Wired != Enum)
	{
		Modify();
		Enum = Wired;
		ReconstructNode();
	}
}

void UK2Node_StateMachine::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Changed = Event.GetMemberPropertyName();
	if (Changed == GET_MEMBER_NAME_CHECKED(UK2Node_StateMachine, bEnters) || Changed == GET_MEMBER_NAME_CHECKED(UK2Node_StateMachine, bExits)
		|| Changed == GET_MEMBER_NAME_CHECKED(UK2Node_StateMachine, MachineName) || Changed == GET_MEMBER_NAME_CHECKED(UK2Node_StateMachine, Enum))
	{
		ReconstructNode();
	}
}

// Unreal checks a node after it's expanded, which breaks its links: so the checks run as it expands
void UK2Node_StateMachine::Check(FCompilerResultsLog& MessageLog) const
{
	const UEdGraphPin* State = FindPin(PN_State);
	if (!Enum || !State || State->LinkedTo.IsEmpty())
	{
		MessageLog.Error(*LOCTEXT("NoState", "Wire the State pin of @@ from a Get of one of the Blueprint's own variables of a C++ enum.").ToString(), this);
		return;
	}
	for (const UEdGraphPin* Pin : Pins)
	{
		if (Pin->bOrphanedPin && Pin->LinkedTo.Num())
		{
			MessageLog.Error(*FText::Format(LOCTEXT("Orphaned", "@@ has no {0} pin anymore, which still has wires: take them off, or wire them to a pin it has."),
				FText::FromName(Pin->PinName)).ToString(), this);
		}
	}
	if (!Enum->IsNative())
	{
		MessageLog.Error(*LOCTEXT("NotNative", "@@ runs over a C++ enum, UENUM(BlueprintType): the match has no Blueprint enums.").ToString(), this);
	}
	if (MachineName.IsNone())
	{
		MessageLog.Error(*LOCTEXT("NoName", "Give @@ a Machine Name in its Details.").ToString(), this);
	}
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(this);
	TArray<UK2Node_StateMachine*> All;
	if (Blueprint)
	{
		FBlueprintEditorUtils::GetAllNodesOfClass(Blueprint, All);
	}
	// What is compiled is a copy of the graph's node, not one of the Blueprint's: so one of them is this node's original
	const UK2Node_StateMachine* First = nullptr;
	for (const UK2Node_StateMachine* Other : All)
	{
		if (Other->MachineName != MachineName)
		{
			continue;
		}
		if (First)
		{
			MessageLog.Error(*LOCTEXT("TwoNodes", "@@ and @@ have one Machine Name. Each machine is one node: run it from one place, or give the other its own name.").ToString(), First, Other);
			break;
		}
		First = Other;
	}
}

// Unreal's own run of the graph never has the match, so here the node only goes on to Then
void UK2Node_StateMachine::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	Check(CompilerContext.MessageLog);
	UEdGraphPin* Then = FindPin(S::PN_Then);
	if (Then && Then->LinkedTo.Num())
	{
		UEdGraphPin* To = Then->LinkedTo[0];
		for (UEdGraphPin* From : TArray<UEdGraphPin*>(GetExecPin()->LinkedTo))
		{
			From->MakeLinkTo(To);
		}
	}
	BreakAllNodeLinks();
}

void UK2Node_StateMachine::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	if (ActionRegistrar.IsOpenForRegistration(GetClass()))
	{
		ActionRegistrar.AddBlueprintAction(GetClass(), UBlueprintNodeSpawner::Create(GetClass()));
	}
}

FText UK2Node_StateMachine::GetMenuCategory() const
{
	return LOCTEXT("StateMachineCategory", "Cheetah|Match");
}

#undef LOCTEXT_NAMESPACE
