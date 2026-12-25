#include "K2Node_MatchEvent.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintActionFilter.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CustomEvent.h"
#include "GraphEditorSettings.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "KismetCompiler.h"
#include "PurrNames.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const FName UK2Node_MatchEvent::PN_Event = TEXT("Event");
const FName UK2Node_MatchEvent::PN_Input = TEXT("Input");
const FName UK2Node_MatchEvent::PN_Was = TEXT("Was");
const FName UK2Node_MatchEvent::PN_Now = TEXT("Now");

static bool IsOfPlayer(EMatchHeard Hears)
{
	return Hears == EMatchHeard::PlayerJoined || Hears == EMatchHeard::PlayerLeft;
}

static bool IsOfSight(EMatchHeard Hears)
{
	return Hears == EMatchHeard::Shown || Hears == EMatchHeard::Hidden;
}

// One that has what no machine is given: who is shown something. Only the match hears it
static bool IsMatchsAlone(const UScriptStruct* Struct)
{
	for (TFieldIterator<FProperty> It(Struct); It; ++It)
	{
		const FArrayProperty* Array = CastField<FArrayProperty>(*It);
		const FStructProperty* Its = CastField<FStructProperty>(Array ? Array->Inner : *It);
		if (Its && (Its->Struct == FAudience::StaticStruct() || Its->Struct == FVisibilityGroup::StaticStruct() || IsMatchsAlone(Its->Struct)))
		{
			return true;
		}
	}
	return false;
}

bool UK2Node_MatchEvent::CanWatch(const FProperty* Property)
{
	if (const FStructProperty* Struct = CastField<FStructProperty>(Property))
	{
		if (Struct->Struct == FMatchTask::StaticStruct() || Struct->Struct == FAudience::StaticStruct() || Struct->Struct == FVisibilityGroup::StaticStruct())
		{
			return false;
		}
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
		{
			if (!CanWatch(*It))
			{
				return false;
			}
		}
		return true;
	}
	if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Property)) // A component stays the one it is
	{
		return Object->PropertyClass && (Object->IsA<FClassProperty>() || Object->PropertyClass->IsChildOf(ASimulatedActor::StaticClass()));
	}
	return Property->IsA<FNumericProperty>() || Property->IsA<FBoolProperty>() || Property->IsA<FEnumProperty>() || Property->IsA<FInterfaceProperty>();
}

const FProperty* UK2Node_MatchEvent::Watched() const
{
	UClass* Class = GetBlueprintClassFromNode();
	return Class ? Field.ResolveMember<FProperty>(Class) : nullptr;
}

bool UK2Node_MatchEvent::HearsWhat(const UK2Node_MatchEvent& Other) const
{
	return Hears == Other.Hears && Event == Other.Event && (Hears != EMatchHeard::Changed || Field.GetMemberName() == Other.Field.GetMemberName());
}

FString UK2Node_MatchEvent::EventName() const
{
	if (Hears == EMatchHeard::Changed)
	{
		return Purr::CodeName(Field.GetMemberName().ToString());
	}
	if (Hears == EMatchHeard::PlayerJoined || Hears == EMatchHeard::PlayerLeft || IsOfSight(Hears))
	{
		return StaticEnum<EMatchHeard>()->GetNameStringByValue(int64(Hears));
	}
	return Event && !Event->IsNative() ? Purr::CodeName(*Event).Mid(1) : GetNameSafe(Event);
}

FName UK2Node_MatchEvent::MethodName() const
{
	// A structure made in the editor may be moved or renamed with no Blueprint compiled for it, so its name isn't in here
	return *FString::Printf(TEXT("On%s%s_%08x"), Event && !Event->IsNative() ? TEXT("Structure") : *EventName(), Hears == EMatchHeard::Changed ? TEXT("Changed") : TEXT(""), NodeGuid.A ^ NodeGuid.B ^ NodeGuid.C ^ NodeGuid.D);
}

void UK2Node_MatchEvent::AllocateDefaultPins()
{
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then);
	if (Hears == EMatchHeard::Changed)
	{
		FEdGraphPinType Type;
		if (const FProperty* Property = Watched(); Property && GetDefault<S>()->ConvertPropertyToPinType(Property, Type))
		{
			CreatePin(EGPD_Output, Type, PN_Was);
			CreatePin(EGPD_Output, Type, PN_Now);
		}
	}
	else if (UScriptStruct* Says = IsOfPlayer(Hears) ? FPlayerID::StaticStruct() : Event.Get())
	{
		CreatePin(EGPD_Output, S::PC_Struct, Says, IsOfPlayer(Hears) ? FName(TEXT("Player")) : Hears == EMatchHeard::Input ? PN_Input : PN_Event);
		if (Hears == EMatchHeard::PlayerJoined) // Whether they were in this match before
		{
			CreatePin(EGPD_Output, S::PC_Boolean, TEXT("bRejoined"));
		}
	}
	Super::AllocateDefaultPins();
}

FText UK2Node_MatchEvent::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (Hears == EMatchHeard::Changed)
	{
		const FText Variable = FText::FromString(FName::NameToDisplayString(Field.GetMemberName().ToString(), false));
		return FText::Format(bLocal ? LOCTEXT("ChangedHere", "On {0} Changed (Local)") : LOCTEXT("ChangedInMatch", "On {0} Changed (Simulated)"), Variable);
	}
	const FText Name = FText::FromString(Event && !Event->IsNative() ? Event->GetName() : FName::NameToDisplayString(EventName(), false)); // As its Make node has it
	if (Hears == EMatchHeard::Input)
	{
		return FText::Format(LOCTEXT("TickWithInput", "Simulated Tick ({0})"), Name);
	}
	return FText::Format(bLocal ? LOCTEXT("HeardHere", "On {0} (Local)") : LOCTEXT("HeardInMatch", "On {0} (Simulated)"), Name);
}

FText UK2Node_MatchEvent::GetTooltipText() const
{
	if (Hears == EMatchHeard::Input)
	{
		return LOCTEXT("TickWithInputTip", "Each tick of the match, the same on every machine, with the input the Actor's player set with Set Input.");
	}
	if (Hears == EMatchHeard::Changed)
	{
		return bLocal ? LOCTEXT("ChangedHereTip", "Runs on this machine when the match changed the variable: for a health bar, a sound or an effect. It changes nothing in the match.")
			: LOCTEXT("ChangedInMatchTip", "Runs in the match in the tick that changed the variable, after everything else in it, the same on every machine.");
	}
	if (IsOfSight(Hears))
	{
		return Hears == EMatchHeard::Shown ? LOCTEXT("ShownTip", "Runs on this machine when the Actor comes to be on it: by a spawn, by joining its match, or as Match Set Visibility shows it to this player.")
			: LOCTEXT("HiddenTip", "Runs on this machine as Match Set Visibility stops showing the Actor to this player, just before it goes. The match still has it.");
	}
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
	if (Hears == EMatchHeard::Input && !Event)
	{
		MessageLog.Error(*LOCTEXT("NoInput", "@@ has lost its input: the C++ USTRUCT was renamed or removed, or the structure's asset deleted. Delete the node, and add the Simulated Tick that has the input's name.").ToString(), this);
	}
	if (Hears == EMatchHeard::Changed && !Watched())
	{
		MessageLog.Error(*LOCTEXT("NoVariable", "@@ has lost its variable: it was removed, or renamed in C++. Delete the node, and add the one for the variable it should hear.").ToString(), this);
	}
	if (Hears == EMatchHeard::Event && !Event)
	{
		MessageLog.Error(*LOCTEXT("NoEvent", "@@ has lost its event: the C++ USTRUCT was renamed or removed, or the structure's asset deleted. Delete the node, and add the one for the event it should hear.").ToString(), this);
	}
}

void UK2Node_MatchEvent::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	if (!bLocal || (Pins.Num() < 2 && !IsOfSight(Hears))) // The match's to run, never Unreal's
	{
		BreakAllNodeLinks();
		return;
	}
	const UK2Node_MatchEvent* Drawn = Cast<UK2Node_MatchEvent>(CompilerContext.MessageLog.FindSourceObject(this));
	UK2Node_CustomEvent* Heard = CompilerContext.SpawnIntermediateNode<UK2Node_CustomEvent>(this, SourceGraph);
	Heard->CustomFunctionName = (Drawn ? Drawn : this)->MethodName();
	Heard->bInternalEvent = true;
	Heard->AllocateDefaultPins();
	CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Then), *Heard->FindPinChecked(S::PN_Then));
	for (UEdGraphPin* Says : Pins)
	{
		if (Says->Direction == EGPD_Output && Says->PinName != S::PN_Then && !Says->ParentPin && !Says->bOrphanedPin)
		{
			CompilerContext.MovePinLinksToIntermediate(*Says, *Heard->CreateUserDefinedPin(Says->PinName, Says->PinType, EGPD_Output, false));
		}
	}
	BreakAllNodeLinks();
}

FText UK2Node_MatchEvent::GetMenuCategory() const
{
	return LOCTEXT("EventCategory", "Cheetah|Events");
}

FBlueprintNodeSignature UK2Node_MatchEvent::GetSignature() const
{
	FBlueprintNodeSignature Signature = Super::GetSignature();
	Signature.AddNamedValue(TEXT("Hears"), Hears == EMatchHeard::Changed ? FString::Printf(TEXT("%s of %s"), *EventName(), *GetPathNameSafe(Of)) : EventName());
	Signature.AddNamedValue(TEXT("Local"), bLocal ? TEXT("1") : TEXT("0"));
	return Signature;
}

// A variable's events are for the graphs of the class that has it, and of what derives from it
bool UK2Node_MatchEvent::IsActionFilteredOut(const FBlueprintActionFilter& Filter)
{
	for (const UBlueprint* Blueprint : Filter.Context.Blueprints)
	{
		if (Hears == EMatchHeard::Changed && Of && !(Blueprint->GeneratedClass && Blueprint->GeneratedClass->IsChildOf(Of->GetAuthoritativeClass())))
		{
			return true;
		}
	}
	return Super::IsActionFilteredOut(Filter);
}

void UK2Node_MatchEvent::HandleVariableRenamed(UBlueprint* InBlueprint, UClass* InVariableClass, UEdGraph* InGraph, const FName& InOldVarName, const FName& InNewVarName)
{
	const UClass* Mine = InBlueprint->GeneratedClass;
	if (Hears == EMatchHeard::Changed && Mine && Mine->IsChildOf(InVariableClass) && Field.GetMemberName() == InOldVarName)
	{
		Modify();
		Field.SetSelfMember(InNewVarName);
	}
}

bool UK2Node_MatchEvent::ReferencesVariable(const FName& InVarName, const UStruct* InScope) const
{
	return Hears == EMatchHeard::Changed && !InScope && Field.GetMemberName() == InVarName;
}

// Kept under the Blueprint whose variables they are, else, for a native class's, under the node's own class: the database
// takes a class and an asset by functions of their own
static void AddChanges(FBlueprintActionDatabaseRegistrar& ActionRegistrar, const UBlueprint* Blueprint, UClass* Class, UClass* NodeClass)
{
	for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		// What the match has and a graph reads
		if (!It->HasAnyPropertyFlags(CPF_BlueprintVisible) || It->HasAnyPropertyFlags(CPF_Transient) || !UK2Node_MatchEvent::CanWatch(*It))
		{
			continue;
		}
		for (const bool bHere : { false, true })
		{
			UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(NodeClass);
			Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda([bHere, Property = TWeakFieldPtr<FProperty>(*It), Class = TWeakObjectPtr<UClass>(Class)](UEdGraphNode* Node, bool)
			{
				UK2Node_MatchEvent* New = CastChecked<UK2Node_MatchEvent>(Node);
				New->Hears = EMatchHeard::Changed;
				New->bLocal = bHere;
				New->Of = Class.Get();
				if (Property.IsValid())
				{
					New->Field.SetFromField<FProperty>(Property.Get(), true);
				}
			});
			Blueprint ? ActionRegistrar.AddBlueprintAction(Blueprint, Spawner) : ActionRegistrar.AddBlueprintAction(NodeClass, Spawner);
		}
	}
}

void UK2Node_MatchEvent::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	const UBlueprint* Blueprint = Cast<UBlueprint>(ActionRegistrar.GetActionKeyFilter());
	if (Blueprint && Blueprint->IsAsset() && Blueprint->SkeletonGeneratedClass && Purr::IsSimulated(Blueprint->SkeletonGeneratedClass))
	{
		AddChanges(ActionRegistrar, Blueprint, Blueprint->SkeletonGeneratedClass, GetClass());
	}
	auto Spawns = [Class = GetClass()](EMatchHeard Heard, UScriptStruct* Struct, bool bHere)
	{
		UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(Class);
		Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda([Heard, bHere, Of = TWeakObjectPtr<UScriptStruct>(Struct)](UEdGraphNode* Node, bool)
		{
			UK2Node_MatchEvent* New = CastChecked<UK2Node_MatchEvent>(Node);
			New->Hears = Heard;
			New->Event = Of.Get();
			New->bLocal = bHere;
			New->bWithOwner = Heard == EMatchHeard::Input;
		});
		return Spawner;
	};
	// A structure made in the editor may be an event and may be the input. Each is kept under its asset, so what is made,
	// renamed or deleted while the editor is open is listed as it is
	for (const TPair<EMatchHeard, bool>& Way : { TPair<EMatchHeard, bool>(EMatchHeard::Event, false), TPair<EMatchHeard, bool>(EMatchHeard::Event, true), TPair<EMatchHeard, bool>(EMatchHeard::Input, false) })
	{
		ActionRegistrar.RegisterStructActions(FBlueprintActionDatabaseRegistrar::FMakeStructSpawnerDelegate::CreateLambda([&Spawns, &Way](const UScriptStruct* Struct) -> UBlueprintNodeSpawner*
		{
			return Struct->IsNative() ? nullptr : Spawns(Way.Key, const_cast<UScriptStruct*>(Struct), Way.Value);
		}));
	}
	if (!ActionRegistrar.IsOpenForRegistration(GetClass()))
	{
		return;
	}
	auto Add = [&](EMatchHeard Heard, UScriptStruct* Struct, bool bHere) { ActionRegistrar.AddBlueprintAction(GetClass(), Spawns(Heard, Struct, bHere)); };
	// The match's own are events of ASimulatedActor
	Add(EMatchHeard::PlayerJoined, nullptr, true);
	Add(EMatchHeard::PlayerLeft, nullptr, true);
	Add(EMatchHeard::Shown, nullptr, true);
	Add(EMatchHeard::Hidden, nullptr, true);
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (It->HasAnyClassFlags(CLASS_Native) && Purr::IsSimulated(*It))
		{
			AddChanges(ActionRegistrar, nullptr, *It, GetClass());
		}
	}
	for (TObjectIterator<UScriptStruct> It; It; ++It)
	{
		if (*It != FMatchEvent::StaticStruct() && It->IsChildOf(FMatchEvent::StaticStruct()) && S::IsAllowableBlueprintVariableType(*It))
		{
			Add(EMatchHeard::Event, *It, false);
			if (!IsMatchsAlone(*It))
			{
				Add(EMatchHeard::Event, *It, true);
			}
		}
		if (*It != FMatchInput::StaticStruct() && It->IsChildOf(FMatchInput::StaticStruct()) && S::IsAllowableBlueprintVariableType(*It))
		{
			Add(EMatchHeard::Input, *It, false);
		}
	}
}

#undef LOCTEXT_NAMESPACE
