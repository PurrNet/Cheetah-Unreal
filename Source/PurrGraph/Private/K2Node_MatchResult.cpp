#include "K2Node_MatchResult.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Knot.h"
#include "K2Node_SetFieldsInStruct.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "KismetCompiler.h"
#include "PurrNames.h"
#include "PurrNodes.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const FName UK2Node_MatchResult::PN_Result = TEXT("Result");

void UK2Node_MatchResult::AllocateDefaultPins()
{
	if (bSets)
	{
		CreatePin(EGPD_Input, S::PC_Exec, S::PN_Execute);
		CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then);
	}
	if (Struct)
	{
		CreatePin(bSets ? EGPD_Input : EGPD_Output, S::PC_Struct, Struct, PN_Result);
	}
	Super::AllocateDefaultPins();
}

FText UK2Node_MatchResult::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const FText Name = Struct ? Struct->GetDisplayNameText() : LOCTEXT("NoResultName", "None");
	return FText::Format(bSets ? LOCTEXT("SetResult", "Set Match Result ({0})") : LOCTEXT("GetResult", "Get Match Result ({0})"), Name);
}

FText UK2Node_MatchResult::GetTooltipText() const
{
	return bSets ? LOCTEXT("SetResultTip", "Sets what the match comes to: the winner, the scores. In a simulated graph, in any tick; what the tick of Match Finish leaves is final. To change one part of it, wire Get Match Result to a Set Members node.")
		: LOCTEXT("GetResultTip", "What the match came to so far, and once it's over what it came to: for a score or a winner screen. In a simulated graph, a Set Members node wired to it changes it.");
}

FText UK2Node_MatchResult::GetKeywords() const
{
	return LOCTEXT("ResultKeywords", "purr cheetah winner score finish end outcome placement");
}

FSlateIcon UK2Node_MatchResult::GetIconAndTint(FLinearColor& OutColor) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "Kismet.AllClasses.VariableIcon");
}

// Only simulated code sets it: a simulated Blueprint's, or a library's or a macro's that one may use
bool UK2Node_MatchResult::IsCompatibleWithGraph(const UEdGraph* Graph) const
{
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	const bool bLibrary = Blueprint && (Blueprint->BlueprintType == BPTYPE_FunctionLibrary || Blueprint->BlueprintType == BPTYPE_MacroLibrary);
	return Super::IsCompatibleWithGraph(Graph) && (!bSets || bLibrary || (Blueprint && Purr::IsSimulated(Blueprint->ParentClass)));
}

bool UK2Node_MatchResult::HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const
{
	if (Struct && OptionalOutput)
	{
		OptionalOutput->AddUnique(Struct);
	}
	const bool bSuper = Super::HasExternalDependencies(OptionalOutput);
	return bSuper || Struct;
}

void UK2Node_MatchResult::EarlyValidation(FCompilerResultsLog& MessageLog) const
{
	Super::EarlyValidation(MessageLog);
	if (!Struct)
	{
		MessageLog.Error(*LOCTEXT("NoResult", "@@ has lost its result: the C++ USTRUCT was renamed or removed, or the structure's asset deleted. Delete the node, and add the one that has the result's name.").ToString(), this);
	}
}

// The nodes that change a struct where it is, wired to this pin
static void Changed(const UEdGraphPin* Pin, TArray<UEdGraphNode*>& Out, int32 Deep = 0)
{
	for (const UEdGraphPin* To : Pin->LinkedTo)
	{
		UEdGraphNode* Node = To->GetOwningNode();
		if (const UK2Node_Knot* Knot = Cast<UK2Node_Knot>(Node); Knot && Deep < 64)
		{
			for (const UEdGraphPin* One : Knot->Pins)
			{
				if (One->Direction == EGPD_Output) Changed(One, Out, Deep + 1);
			}
		}
		else if (Node->IsA<UK2Node_SetFieldsInStruct>() && To->PinName == TEXT("StructRef"))
		{
			Out.AddUnique(Node);
		}
	}
}

void UK2Node_MatchResult::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	auto Calls = [&](FName Name)
	{
		UK2Node_CallFunction* Call = CompilerContext.SpawnIntermediateNode<UK2Node_CallFunction>(this, SourceGraph);
		Call->SetFromFunction(UPurrMatchNodes::StaticClass()->FindFunctionByName(Name));
		Call->AllocateDefaultPins();
		return Call;
	};
	// The match runs a simulated graph, and Unreal the others, where nothing changes the match's: each says so as it runs
	const FName Cant = GET_FUNCTION_NAME_CHECKED(UPurrMatchNodes, CantSetMatchResult);
	UEdGraphPin* Result = FindPin(PN_Result);
	if (bSets)
	{
		UK2Node_CallFunction* Says = Calls(Cant);
		CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Execute), *Says->GetExecPin());
		CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Then), *Says->GetThenPin());
	}
	else if (Result)
	{
		TArray<UEdGraphNode*> Changes;
		Changed(Result, Changes);
		for (UEdGraphNode* Node : Changes)
		{
			UEdGraphPin* Runs = Node->FindPinChecked(S::PN_Execute, EGPD_Input);
			UK2Node_CallFunction* Says = Calls(Cant);
			CompilerContext.MovePinLinksToIntermediate(*Runs, *Says->GetExecPin());
			Says->GetThenPin()->MakeLinkTo(Runs);
		}
		UEdGraphPin* Gives = Calls(GET_FUNCTION_NAME_CHECKED(UPurrMatchNodes, CopyMatchResult))->FindPinChecked(PN_Result);
		Gives->PinType = Result->PinType;
		CompilerContext.MovePinLinksToIntermediate(*Result, *Gives);
	}
	BreakAllNodeLinks();
}

void UK2Node_MatchResult::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	auto Spawns = [Class = GetClass()](const UScriptStruct* Of, bool bSet)
	{
		UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(Class);
		Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda([bSet, Its = TWeakObjectPtr<UScriptStruct>(const_cast<UScriptStruct*>(Of))](UEdGraphNode* Node, bool)
		{
			UK2Node_MatchResult* New = CastChecked<UK2Node_MatchResult>(Node);
			New->Struct = Its.Get();
			New->bSets = bSet;
		});
		return Spawner;
	};
	for (const bool bSet : { false, true })
	{
		// A structure made in the editor may be the result, kept under its asset (K2Node_MatchEvent.cpp)
		ActionRegistrar.RegisterStructActions(FBlueprintActionDatabaseRegistrar::FMakeStructSpawnerDelegate::CreateLambda([&Spawns, bSet](const UScriptStruct* Of) -> UBlueprintNodeSpawner*
		{
			return Of->IsNative() ? nullptr : Spawns(Of, bSet);
		}));
		if (!ActionRegistrar.IsOpenForRegistration(GetClass()))
		{
			continue;
		}
		for (TObjectIterator<UScriptStruct> It; It; ++It)
		{
			if (*It != FMatchResult::StaticStruct() && It->IsChildOf(FMatchResult::StaticStruct()) && S::IsAllowableBlueprintVariableType(*It))
			{
				ActionRegistrar.AddBlueprintAction(GetClass(), Spawns(*It, bSet));
			}
		}
	}
}

FText UK2Node_MatchResult::GetMenuCategory() const
{
	return LOCTEXT("ResultCategory", "Cheetah|Match");
}

FBlueprintNodeSignature UK2Node_MatchResult::GetSignature() const
{
	FBlueprintNodeSignature Signature = Super::GetSignature();
	Signature.AddNamedValue(TEXT("Result"), GetPathNameSafe(Struct));
	Signature.AddNamedValue(TEXT("Sets"), bSets ? TEXT("1") : TEXT("0"));
	return Signature;
}

#undef LOCTEXT_NAMESPACE
