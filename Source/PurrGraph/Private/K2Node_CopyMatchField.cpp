#include "K2Node_CopyMatchField.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "Components/ActorComponent.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SimpleConstructionScript.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "KismetCompiler.h"
#include "PurrNames.h"
#include "PurrNodes.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const FName UK2Node_CopyMatchField::PN_Values = TEXT("Values");

// Whether it's a component: one the class makes itself, in its Components panel or its constructor, or one of Unreal's own
static bool IsPart(const FProperty* Is)
{
	const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Is);
	if (!Object || !Object->PropertyClass->IsChildOf(UActorComponent::StaticClass()))
	{
		return false;
	}
	const UBlueprintGeneratedClass* Drawn = Cast<UBlueprintGeneratedClass>(Is->GetOwnerClass());
	return !Purr::IsSimulated(Object->PropertyClass) || (Drawn && Drawn->SimpleConstructionScript && Drawn->SimpleConstructionScript->FindSCSNode(Is->GetFName()))
		|| Object->GetObjectPropertyValue_InContainer(Is->GetOwnerClass()->GetDefaultObject());
}

// Whether the match has it: a variable of a simulated class that isn't this machine's own, a component or a Timeline
static bool IsRead(const FProperty* Is)
{
	return Purr::IsSimulated(Is->GetOwnerClass()) && Is->HasAnyPropertyFlags(CPF_BlueprintVisible) && !Is->HasAnyPropertyFlags(CPF_Transient) && !Is->IsA<FMulticastDelegateProperty>()
		&& !Is->IsA<FDelegateProperty>() && !IsPart(Is);
}

TArray<FString> UK2Node_CopyMatchField::GetFields() const
{
	TArray<FString> Out;
	const UClass* Of = Component ? Component.Get() : Class.Get();
	if (!Component)
	{
		for (const TCHAR* Place : Purr::PlaceFields) Out.Add(Place);
	}
	for (TFieldIterator<FProperty> It(Of); Of && It; ++It)
	{
		if (IsRead(*It)) Out.Add(It->GetName());
	}
	return Out;
}

const FProperty* UK2Node_CopyMatchField::GetVariable() const
{
	const UClass* Of = Component ? Component.Get() : Class.Get();
	const FProperty* Is = Of ? FindFProperty<FProperty>(Of, Field) : nullptr;
	return Is && IsRead(Is) ? Is : nullptr;
}

void UK2Node_CopyMatchField::AllocateDefaultPins()
{
	CreatePin(EGPD_Input, S::PC_Exec, S::PN_Execute);
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then);
	FEdGraphPinType Type;
	Type.PinCategory = S::PC_Wildcard;
	if (const UScriptStruct* Place = Component ? nullptr : Purr::FieldOfPlace(Field))
	{
		Type.PinCategory = S::PC_Struct;
		Type.PinSubCategoryObject = const_cast<UScriptStruct*>(Place);
	}
	else if (const FProperty* Is = GetVariable())
	{
		GetDefault<S>()->ConvertPropertyToPinType(Is, Type);
	}
	if (!Type.IsContainer()) // An array of arrays is none
	{
		Type.ContainerType = EPinContainerType::Array;
		CreatePin(EGPD_Output, Type, PN_Values)->PinToolTip = TEXT("What each of them has, in one order for every variable of the class in a frame.");
	}
	Super::AllocateDefaultPins();
}

FText UK2Node_CopyMatchField::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	if (TitleType == ENodeTitleType::MenuTitle || !Class || Field.IsNone())
	{
		return LOCTEXT("CopyField", "Copy Match Field");
	}
	const FProperty* Is = GetVariable();
	const FText Name = Is ? Is->GetDisplayNameText() : FText::FromName(Field);
	return FText::Format(LOCTEXT("CopyFieldOf", "Copy {0} of every {1}"), Name, Class->GetDisplayNameText());
}

FText UK2Node_CopyMatchField::GetTooltipText() const
{
	return LOCTEXT("CopyFieldTip", "One variable of every Actor of a simulated class, or where each of them is, in an array: for an instanced mesh, a Niagara system or a map of thousands, in one node. Choose the class and the variable in its Details.");
}

FText UK2Node_CopyMatchField::GetKeywords() const
{
	return LOCTEXT("CopyFieldKeywords", "purr batch array all actors instances niagara copy to read variable");
}

FSlateIcon UK2Node_CopyMatchField::GetIconAndTint(FLinearColor& OutColor) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "Kismet.AllClasses.FunctionIcon");
}

bool UK2Node_CopyMatchField::HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const
{
	if (OptionalOutput)
	{
		for (UClass* One : { Class.Get(), Component.Get() })
		{
			if (One) OptionalOutput->AddUnique(One);
		}
	}
	const bool bSuper = Super::HasExternalDependencies(OptionalOutput);
	return bSuper || Class || Component;
}

void UK2Node_CopyMatchField::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	const FName Changed = Event.GetPropertyName();
	if (Changed == GET_MEMBER_NAME_CHECKED(UK2Node_CopyMatchField, Class) || Changed == GET_MEMBER_NAME_CHECKED(UK2Node_CopyMatchField, Component))
	{
		Field = GetFields().Contains(Field.ToString()) ? Field : NAME_None;
	}
	ReconstructNode();
	GetGraph()->NotifyGraphChanged();
}

void UK2Node_CopyMatchField::EarlyValidation(FCompilerResultsLog& MessageLog) const
{
	Super::EarlyValidation(MessageLog);
	if (!Class)
	{
		MessageLog.Error(*LOCTEXT("CopyNoClass", "@@ reads no class. Select it, and choose its Class in the Details panel.").ToString(), this);
	}
	else if (Field.IsNone())
	{
		MessageLog.Error(*LOCTEXT("CopyNoField", "@@ reads no variable. Select it, and choose its Field in the Details panel.").ToString(), this);
	}
	else if (const FProperty* Is = GetVariable(); !Is && (Component || !Purr::FieldOfPlace(Field)))
	{
		MessageLog.Error(*FText::Format(LOCTEXT("CopyNotThere", "@@ reads {0}, which {1} hasn't, or which isn't the match's. Select it, and choose its Field in the Details panel."), FText::FromName(Field),
			(Component ? Component.Get() : Class.Get())->GetDisplayNameText()).ToString(), this);
	}
	else if (!FindPin(PN_Values))
	{
		MessageLog.Error(*FText::Format(LOCTEXT("CopyOfMany", "@@ reads {0}, which is an array, a set or a map of its own, and Unreal has no array of those. Read it from each Actor: Get All Actors Of Class, and a For Each Loop."), FText::FromName(Field)).ToString(), this);
	}
}

void UK2Node_CopyMatchField::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	if (UEdGraphPin* Values = FindPin(PN_Values); Values && Class)
	{
		UK2Node_CallFunction* Call = CompilerContext.SpawnIntermediateNode<UK2Node_CallFunction>(this, SourceGraph);
		Call->SetFromFunction(UPurrMatchNodes::StaticClass()->FindFunctionByName(GET_FUNCTION_NAME_CHECKED(UPurrMatchNodes, CopyMatchField)));
		Call->AllocateDefaultPins();
		Call->FindPinChecked(TEXT("Class"))->DefaultObject = Class;
		Call->FindPinChecked(TEXT("Component"))->DefaultObject = Component;
		Call->FindPinChecked(TEXT("Field"))->DefaultValue = Field.ToString();
		UEdGraphPin* Into = Call->FindPinChecked(PN_Values);
		Into->PinType = Values->PinType;
		CompilerContext.MovePinLinksToIntermediate(*Values, *Into);
		CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Execute), *Call->GetExecPin());
		CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Then), *Call->GetThenPin());
	}
	BreakAllNodeLinks();
}

void UK2Node_CopyMatchField::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	if (ActionRegistrar.IsOpenForRegistration(GetClass()))
	{
		ActionRegistrar.AddBlueprintAction(GetClass(), UBlueprintNodeSpawner::Create(GetClass()));
	}
}

FText UK2Node_CopyMatchField::GetMenuCategory() const
{
	return LOCTEXT("CopyFieldCategory", "Cheetah|Match");
}

#undef LOCTEXT_NAMESPACE
