#include "K2Node_MatchCommand.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "GraphEditorSettings.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "KismetCompiler.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const FName UK2Node_MatchCommand::PN_Sender = TEXT("Sender");

const UK2Node_CustomEvent* UK2Node_MatchCommand::GetCommand() const
{
	const UEdGraphPin* Pin = FindPin(S::PN_Execute);
	const UEdGraphPin* From = Pin && Pin->LinkedTo.Num() == 1 ? FBlueprintEditorUtils::FindFirstCompilerRelevantLinkedPin(Pin->LinkedTo[0]) : nullptr;
	return From ? Cast<UK2Node_CustomEvent>(From->GetOwningNode()) : nullptr;
}

const UK2Node_MatchCommand* UK2Node_MatchCommand::Of(const UEdGraphNode* Event)
{
	const UEdGraphPin* Then = Event ? Event->FindPin(S::PN_Then) : nullptr;
	const UEdGraphPin* To = Then && Then->LinkedTo.Num() ? FBlueprintEditorUtils::FindFirstCompilerRelevantLinkedPin(Then->LinkedTo[0]) : nullptr;
	return To ? Cast<UK2Node_MatchCommand>(To->GetOwningNode()) : nullptr;
}

static bool IsMathStruct(const UScriptStruct* Of)
{
	return Of == TBaseStructure<FVector>::Get() || Of == TBaseStructure<FVector2D>::Get() || Of == TBaseStructure<FRotator>::Get()
		|| Of == TBaseStructure<FQuat>::Get() || Of == FPlayerID::StaticStruct();
}

// A project's USTRUCT that Purr::PackStruct lays out: numbers, bools, enums, vectors, simulated Actors and such structs
static bool TakesStruct(const UScriptStruct* Struct)
{
	if (!Struct || Struct->GetSuperStruct())
	{
		return false;
	}
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		if (const FStructProperty* Inner = CastField<FStructProperty>(*It))
		{
			if (!IsMathStruct(Inner->Struct) && !TakesStruct(Inner->Struct)) return false;
		}
		else if (const FObjectProperty* Object = CastField<FObjectProperty>(*It))
		{
			if (!Purr::IsPointedAt(Object->PropertyClass)) return false;
		}
		else if (!It->IsA<FNumericProperty>() && !It->IsA<FBoolProperty>() && !It->IsA<FEnumProperty>())
		{
			return false;
		}
	}
	return true;
}

// Purr::PackValue packs these
bool UK2Node_MatchCommand::Takes(const FEdGraphPinType& Type)
{
	const FName Kind = Type.PinCategory;
	const UObject* Of = Type.PinSubCategoryObject.Get();
	if (Type.IsSet() || Type.IsMap() || (Type.IsArray() && Kind == S::PC_String))
	{
		return false;
	}
	if (Kind == S::PC_Struct)
	{
		const UScriptStruct* Struct = Cast<UScriptStruct>(Of);
		return IsMathStruct(Struct) || TakesStruct(Struct);
	}
	if (Kind == S::PC_Object)
	{
		const UClass* Class = Cast<UClass>(Of);
		return Purr::IsPointedAt(Class);
	}
	return Kind == S::PC_Boolean || Kind == S::PC_Int || Kind == S::PC_Int64 || Kind == S::PC_Real || Kind == S::PC_Float || Kind == S::PC_Double
		|| Kind == S::PC_String || Kind == S::PC_Byte || Kind == S::PC_Enum;
}

void UK2Node_MatchCommand::AllocateDefaultPins()
{
	CreatePin(EGPD_Input, S::PC_Exec, S::PN_Execute);
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then)->PinFriendlyName = bLocal ? LOCTEXT("OnThisMachine", "On this machine") : LOCTEXT("InTheMatch", "In the match");
	CreatePin(EGPD_Output, S::PC_Struct, FPlayerID::StaticStruct(), PN_Sender)->PinToolTip = TEXT("The player who sent it.");
	Super::AllocateDefaultPins();
}

FText UK2Node_MatchCommand::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (bLocal) return LOCTEXT("DevLocal", "Match Command (Dev, Local)");
	return LOCTEXT("Command", "Match Command");
}

FText UK2Node_MatchCommand::GetTooltipText() const
{
	if (bLocal) return LOCTEXT("LocalCommandTip", "In development, the console runs this Custom Event immediately on this machine.");
	return LOCTEXT("CommandTip", "Right after a Custom Event, makes it a command: calling the event sends it to the match, and the nodes after this one run there, on every machine.");
}

FText UK2Node_MatchCommand::GetKeywords() const
{
	return LOCTEXT("CommandKeywords", "purr rpc server send replicate");
}

FLinearColor UK2Node_MatchCommand::GetNodeTitleColor() const
{
	return GetDefault<UGraphEditorSettings>()->EventNodeTitleColor;
}

FSlateIcon UK2Node_MatchCommand::GetIconAndTint(FLinearColor& OutColor) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.CustomEvent_16x");
}

bool UK2Node_MatchCommand::IsCompatibleWithGraph(const UEdGraph* Graph) const
{
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	return Blueprint && Purr::IsSimulated(Blueprint->ParentClass)
		&& Graph->GetSchema()->GetGraphType(Graph) == GT_Ubergraph && Super::IsCompatibleWithGraph(Graph);
}

void UK2Node_MatchCommand::ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const
{
	Super::ValidateNodeDuringCompilation(MessageLog);
	const UK2Node_CustomEvent* Event = GetCommand();
	if (!Event)
	{
		const UEdGraphPin* Pin = FindPin(S::PN_Execute);
		if (Pin && Pin->LinkedTo.Num())
		{
			MessageLog.Error(*LOCTEXT("NotAfterEvent", "@@ makes the Custom Event it's wired to a command. Wire it right after one Custom Event, with nothing between.").ToString(), this);
		}
		return;
	}
	if (bLocal && (!bDev || bWithOwnership || bSecret || (Event->FunctionFlags & FUNC_Net) || FindPinChecked(PN_Sender)->LinkedTo.Num()))
	{
		MessageLog.Error(*LOCTEXT("LocalFlags", "On @@ enable Dev, turn off With Ownership, Secret and event replication, and disconnect Sender. Local commands run on this machine.").ToString(), this);
	}
	for (const UEdGraphPin* Pin : Event->Pins)
	{
		if (bLocal && Pin->Direction == EGPD_Output && !Pin->ParentPin && (Pin->PinType.IsArray() ||
			Pin->PinType.PinCategory == S::PC_Object || (Pin->PinType.PinCategory == S::PC_Struct &&
				(!IsMathStruct(Cast<UScriptStruct>(Pin->PinType.PinSubCategoryObject.Get())) || Pin->PinType.PinSubCategoryObject.Get() == FPlayerID::StaticStruct()))))
		{
			MessageLog.Error(*LOCTEXT("LocalType", "On @@ use numbers, booleans, enums, strings, vectors or rotations.").ToString(), Event);
		}
		if (Pin->Direction == EGPD_Output && Pin->PinType.PinCategory != S::PC_Exec && Pin->PinType.PinCategory != S::PC_Delegate && !Pin->ParentPin && !Takes(Pin->PinType))
		{
			MessageLog.Error(*FText::Format(LOCTEXT("CantTake", "A command can't take '{0}', {1}: @@ takes numbers, booleans, enums, text, vectors, rotators, players, simulated Actors, C++ structs of those but text and arrays, and arrays of all of those but text."),
				Pin->GetDisplayName(), S::TypeToText(Pin->PinType)).ToString(), Event);
		}
	}
}

// Here the event only sends itself, each thing it takes first. What comes after is the match's
void UK2Node_MatchCommand::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	if (UK2Node_CustomEvent* Event = const_cast<UK2Node_CustomEvent*>(GetCommand()))
	{
		UEdGraphPin* Last = Event->FindPinChecked(S::PN_Then);
		Last->BreakAllPinLinks();
		if (bLocal)
		{
			CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Then), *Last);
			BreakAllNodeLinks();
			return;
		}
		const UClass* Of = CompilerContext.Blueprint->ParentClass->IsChildOf(ASimulatedActor::StaticClass()) ? ASimulatedActor::StaticClass() : USimulatedComponent::StaticClass();
		auto Call = [&](FName Name)
		{
			UK2Node_CallFunction* Node = CompilerContext.SpawnIntermediateNode<UK2Node_CallFunction>(this, SourceGraph);
			Node->SetFromFunction(Of->FindFunctionByName(Name));
			Node->AllocateDefaultPins();
			Last->MakeLinkTo(Node->GetExecPin());
			Last = Node->GetThenPin();
			return Node;
		};
		for (UEdGraphPin* Pin : TArray<UEdGraphPin*>(Event->Pins))
		{
			if (Pin->Direction == EGPD_Output && Pin->PinType.PinCategory != S::PC_Exec && Pin->PinType.PinCategory != S::PC_Delegate && !Pin->ParentPin)
			{
				UEdGraphPin* Value = Call(TEXT("AddToDrawnCommand"))->FindPinChecked(TEXT("Value"));
				Value->PinType = Pin->PinType;
				Pin->MakeLinkTo(Value);
			}
		}
		Call(TEXT("SendDrawnCommand"))->FindPinChecked(TEXT("Command"))->DefaultValue = Event->CustomFunctionName.ToString();
	}
	BreakAllNodeLinks();
}

void UK2Node_MatchCommand::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	if (ActionRegistrar.IsOpenForRegistration(GetClass()))
	{
		ActionRegistrar.AddBlueprintAction(GetClass(), UBlueprintNodeSpawner::Create(GetClass()));
	}
}

FText UK2Node_MatchCommand::GetMenuCategory() const
{
	return LOCTEXT("CommandCategory", "Cheetah|Events");
}

#undef LOCTEXT_NAMESPACE
