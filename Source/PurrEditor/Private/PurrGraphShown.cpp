// The graphs this machine runs, and not the match: Event Tick, Begin Play, a Local event, a Custom Event no simulated graph
// calls. What one sets of the match's is undone by the next frame, so purr refuses it as it does in a C++ Tick
// (check_shown, compiler/unreal/lower.c). Each such node is a line of PurrEventGraph, a method of the written class's that
// only says what the node touches, and what purr refuses of it is said here in a graph's words.

#include "PurrGraphShown.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_GetArrayItem.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MatchEvent.h"
#include "K2Node_Self.h"
#include "K2Node_Variable.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/BlueprintMapLibrary.h"
#include "Kismet/BlueprintSetLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "PurrAnimator.h"
#include "PurrBody.h"
#include "PurrGraphWriter.h"
#include "PurrNames.h"
#include "PurrWheel.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

namespace
{
	FString TitleOf(const UEdGraphNode* Node)
	{
		return Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" "));
	}

	bool IsEngines(const UClass* Class) // One of the match's that has no variables of the project's
	{
		return Class->IsChildOf(UPurrBodyComponent::StaticClass()) || Class->IsChildOf(UPurrWheelComponent::StaticClass()) || Class->IsChildOf(UPurrAnimatorComponent::StaticClass());
	}
}

void FPurrShownGraphs::Write()
{
	TArray<const UClass*> All;
	Owner.Classes.GetKeys(All);
	for (const UClass* Class : All)
	{
		for (const UEdGraph* Graph : Owner.Classes[Class].Blueprint->UbergraphPages)
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				const UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
				if ((Event || Node->IsA<UK2Node_MatchEvent>()) && Node->IsNodeEnabled() && Owner.WhoRuns(Class, Node) == FPurrBlueprints::ERuns::Machine)
				{
					Left.Add({ Class, Node, TitleOf(Node), Event && Event->GetFunctionName() == TEXT("ReceiveBeginPlay") });
				}
			}
		}
	}
	while (Left.Num())
	{
		At = Left.Pop();
		bool bHad = false;
		Seen.Add(At.Node, &bHad);
		if (!bHad)
		{
			Go();
		}
	}
	for (TPair<const UClass*, TArray<FPurrBlueprints::FLine>>& Of : Lines)
	{
		Of.Value.Insert({ TEXT("void PurrEventGraph()"), nullptr }, 0);
		Of.Value.Insert({ TEXT("{"), nullptr }, 1);
		Of.Value.Add({ TEXT("}"), nullptr });
		Owner.Classes[Of.Key].Methods.Add({ TEXT("PurrEventGraph"), MoveTemp(Of.Value) });
	}
}

void FPurrShownGraphs::Then(const UEdGraphNode* Node)
{
	if (Node)
	{
		Left.Add({ At.Class, Node, At.Event, At.bBegins });
	}
}

// What a node does itself, then what runs after it and what it takes
void FPurrShownGraphs::Go()
{
	const UEdGraphNode* Node = At.Node;
	if (Node->IsNodeEnabled())
	{
		Look(Node);
	}
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (FPurrGraphWriter::IsExec(Pin) != (Pin->Direction == EGPD_Output))
		{
			continue;
		}
		for (const UEdGraphPin* Other : Pin->LinkedTo)
		{
			// An event handed to a node, as to Set Timer by Event, is one the node calls
			const UK2Node_Event* Event = FPurrGraphWriter::IsExec(Pin) ? nullptr : Cast<UK2Node_Event>(Other->GetOwningNode());
			if (!Event)
			{
				Then(Other->GetOwningNode());
			}
			else if (Other->PinName == UK2Node_Event::DelegateOutputName)
			{
				Calls(At.Class, Event->GetFunctionName(), FString(), Node);
			}
		}
	}
}

FString FPurrShownGraphs::Ends(const TCHAR* Do) const
{
	return At.bBegins ? FString::Printf(TEXT("%s in On Spawned (Simulated)."), Do)
		: FString::Printf(TEXT("%s in Simulated Tick or after another simulated event, or after a Match Command node that follows a Custom Event, and call that event here."), Do);
}

void FPurrShownGraphs::Put(const UEdGraphNode* Node, const FString& Line, const FString& Why)
{
	Lines.FindOrAdd(At.Class).Add({ TEXT("	") + Line, Node, Why });
}

// The object a node is of, as `It1->`, with the local that is before it in Before. False for none of the match's
bool FPurrShownGraphs::On(const UEdGraphNode* Node, FString& Before, FString& Is)
{
	const UEdGraphPin* From = FPurrGraphWriter::Past(Node->FindPin(S::PN_Self, EGPD_Input));
	if (!From || Cast<UK2Node_Self>(From->GetOwningNode()))
	{
		return true;
	}
	const UClass* Class = Cast<UClass>(From->PinType.PinSubCategoryObject.Get());
	if (!Class)
	{
		return false;
	}
	if (IsEngines(Class)) // Named by the variable that has it, which purr knows the type of
	{
		const UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(From->GetOwningNode());
		if (!Get || !Variable(Get, Before, Is))
		{
			return false;
		}
		Is += TEXT("->");
		return true;
	}
	Class = const_cast<UClass*>(Class)->GetAuthoritativeClass();
	if (!Purr::IsSimulated(Class) || (Class->ClassGeneratedBy && !Owner.Classes.Contains(Class))) // One nothing of the match's names isn't in it
	{
		return false;
	}
	Is = FString::Printf(TEXT("It%d"), ++Made);
	Before += FString::Printf(TEXT("%s* %s = nullptr; "), *Purr::CodeName(*Class), *Is);
	Is += TEXT("->");
	return true;
}

bool FPurrShownGraphs::Variable(const UK2Node_Variable* Node, FString& Before, FString& Is)
{
	const UClass* Of = Node->VariableReference.IsLocalScope() ? nullptr : Node->GetVariableSourceClass();
	if (!Of || (!Purr::IsSimulated(Of) && !Of->IsChildOf(UPurrWheelComponent::StaticClass())) || !On(Node, Before, Is))
	{
		return false;
	}
	Is += Purr::CodeName(Node->GetVarNameString());
	return true;
}

// A variable that's set, or changed where it is
void FPurrShownGraphs::Sets(const UEdGraphNode* Node, const UK2Node_Variable* Of)
{
	FString Before, Is;
	if (!Variable(Of, Before, Is))
	{
		return;
	}
	const FString Name = Of->GetVarNameString();
	FString Why = FString::Printf(TEXT("%s is this machine's, and %s is the match's: the next frame undoes this. %s"), *At.Event, *Name, *Ends(TEXT("Set it")));
	const UClass* Class = Of->GetVariableSourceClass();
	if (Class->ClassGeneratedBy)
	{
		Why += FString::Printf(TEXT(" Where only this machine needs it, tick Transient in %s's Details, under Advanced."), *Name);
	}
	Put(Node, Before + Is + TEXT(" = 0;"), Why);
}

// The variable a pin that changes what it's given is of
const UK2Node_VariableGet* FPurrShownGraphs::Given(const UEdGraphPin* Pin)
{
	const UEdGraphPin* From = FPurrGraphWriter::Past(Pin);
	while (const UK2Node_GetArrayItem* Item = From ? Cast<UK2Node_GetArrayItem>(From->GetOwningNode()) : nullptr) // One of its items, by reference
	{
		From = FPurrGraphWriter::Past(Item->GetTargetArrayPin());
	}
	return From ? Cast<UK2Node_VariableGet>(From->GetOwningNode()) : nullptr;
}

void FPurrShownGraphs::Look(const UEdGraphNode* Node)
{
	if (const UK2Node_VariableSet* Set = Cast<UK2Node_VariableSet>(Node))
	{
		Sets(Set, Set);
		return;
	}
	if (const UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(Node))
	{
		const UEdGraphPin* Pin = Get->GetValuePin();
		FString Before, Is;
		if (Pin && Pin->PinType.PinSubCategoryObject == FTimerHandle::StaticStruct() && !Pin->PinType.IsContainer() && Variable(Get, Before, Is))
		{
			Put(Get, Before + Is + TEXT(".IsValid();"), FString::Printf(TEXT("%s names a timer of the match's, and %s is this machine's, whose own timers it isn't among. In Simulated Tick set a variable to what this needs of it, "
				"like its Get Timer Remaining Time by Handle, and read that here."), *Get->GetVarNameString(), *At.Event));
		}
		return;
	}
	if (const UK2Node_Composite* Whole = Cast<UK2Node_Composite>(Node))
	{
		Then(Whole->GetEntryNode());
		Then(Whole->GetExitNode());
		return;
	}
	if (const UK2Node_MacroInstance* Macro = Cast<UK2Node_MacroInstance>(Node))
	{
		for (const UEdGraphPin* Pin : Node->Pins) // Increment Int's
		{
			const bool bChanges = Pin->Direction == EGPD_Input && Pin->PinType.bIsReference && !Pin->PinType.bIsConst;
			if (const UK2Node_VariableGet* Get = bChanges ? Given(Pin) : nullptr)
			{
				Sets(Node, Get);
			}
		}
		UEdGraph* Graph = Macro->GetMacroGraph();
		const UBlueprint* Of = Graph ? FBlueprintEditorUtils::FindBlueprintForGraph(Graph) : nullptr;
		if (Of && Purr::IsSimulated(Of->GeneratedClass)) // Only such a one's macros know the match's variables
		{
			UK2Node_Tunnel* Entry = nullptr;
			UK2Node_Tunnel* Exit = nullptr;
			bool bPure = false;
			FKismetEditorUtilities::GetInformationOnMacro(Graph, Entry, Exit, bPure);
			Then(Entry);
			Then(Exit);
		}
		return;
	}
	if (const UK2Node_CreateDelegate* Create = Cast<UK2Node_CreateDelegate>(Node))
	{
		const UEdGraphPin* Object = FPurrGraphWriter::Past(Create->GetObjectInPin());
		if (!Object || Cast<UK2Node_Self>(Object->GetOwningNode()))
		{
			Calls(At.Class, Create->GetFunctionName(), FString(), Node);
		}
		return;
	}
	const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
	const UFunction* Function = Call ? Call->GetTargetFunction() : nullptr;
	const UClass* Of = Function ? Function->GetOwnerClass()->GetAuthoritativeClass() : nullptr;
	if (!Of || !Of->ClassGeneratedBy) // A Blueprint's own function is looked into
	{
		const bool bCollection = Of == UBlueprintMapLibrary::StaticClass() || Of == UBlueprintSetLibrary::StaticClass(); // Whose pins don't say that they change it
		const bool bReads = Function && (Function->HasAnyFunctionFlags(FUNC_BlueprintPure) || Function->GetName().EndsWith(TEXT("_Keys")) || Function->GetName().EndsWith(TEXT("_Values")));
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			const bool bChanges = bCollection ? !bReads && (Pin->PinName == TEXT("TargetMap") || Pin->PinName == TEXT("TargetSet")) : Pin->PinType.bIsReference && !Pin->PinType.bIsConst;
			const UK2Node_VariableGet* Get = bChanges && Pin->Direction == EGPD_Input ? Given(Pin) : nullptr;
			if (Get)
			{
				Sets(Node, Get);
			}
		}
	}
	if (!Of || Cast<UK2Node_CallParentFunction>(Node))
	{
		return;
	}
	if (FPurrBlueprints::IsLibrary(Of)) // What it does to what it's handed is this graph's to answer for
	{
		Then(FPurrBlueprints::EntryOf(Of, Function->GetFName()));
		return;
	}
	FString Name = Function->GetName();
	if (Of == UGameplayStatics::StaticClass() && (Name.StartsWith(TEXT("OpenLevel")) || Name.StartsWith(TEXT("LoadStreamLevel")) || Name.StartsWith(TEXT("UnloadStreamLevel"))))
	{
		const bool bOpens = Name.StartsWith(TEXT("Open"));
		Put(Node, TEXT("UGameplayStatics::") + Name + TEXT("(this);"), FString::Printf(TEXT("%s is this machine's, and which levels the match is in is the match's: %s. %s %s"), *At.Event,
			bOpens ? TEXT("this would take this machine alone out of it") : TEXT("this would do it on this machine alone"), *Ends(TEXT("Do this")),
			bOpens ? TEXT("To leave the match, as for a menu, do it in a widget, the Player Controller or the Game Mode.") : TEXT("For a level with nothing of the match's in it, do it in a Blueprint that isn't simulated.")));
		return;
	}
	if (FPurrGraphWriter::IsTimer(Function))
	{
		const UEdGraphPin* Named = Node->FindPin(TEXT("FunctionName"), EGPD_Input);
		const UEdGraphPin* Object = FPurrGraphWriter::Past(Node->FindPin(TEXT("Object"), EGPD_Input));
		if (!Named || Named->LinkedTo.Num() || Named->DefaultValue.IsEmpty() || (Object && !Cast<UK2Node_Self>(Object->GetOwningNode())))
		{
			return;
		}
		if (Name.Contains(TEXT("SetTimer")))
		{
			Calls(At.Class, FName(*Named->DefaultValue), FString(), Node);
			return;
		}
		const FString Handle = TEXT("Timer_") + Purr::CodeName(Named->DefaultValue);
		if (Owner.Classes[At.Class].Timers.Contains(Handle))
		{
			Put(Node, Handle + TEXT(".IsValid();"), FString::Printf(TEXT("The timer that calls %s is the match's, and %s is this machine's, whose own timers it isn't among. %s"), *Named->DefaultValue, *At.Event,
				Name.Contains(TEXT("Get")) || Name.Contains(TEXT("Is")) || Name.Contains(TEXT("Exists")) ? TEXT("Ask it in Simulated Tick, set a variable to what it gives, and read that here.") : *Ends(TEXT("Do this"))));
		}
		return;
	}
	FString Before, Is;
	if (!On(Node, Before, Is))
	{
		return;
	}
	if (IsEngines(Of))
	{
		if (!Function->HasAnyFunctionFlags(FUNC_BlueprintPure))
		{
			Put(Node, Before + Is + Name + TEXT("();"), FString::Printf(TEXT("%s is this machine's, and what %s changes is the match's: it does nothing here. %s"), *At.Event, *TitleOf(Node), *Ends(TEXT("Do this"))));
		}
		return;
	}
	if (Purr::IsSimulated(Of) && Of != ASimulatedActor::StaticClass() && Of != USimulatedComponent::StaticClass())
	{
		const UEdGraphPin* Target = FPurrGraphWriter::Past(Node->FindPin(S::PN_Self, EGPD_Input));
		const UClass* On = Is.IsEmpty() || !Target ? At.Class : CastChecked<UClass>(Target->PinType.PinSubCategoryObject.Get());
		Calls(const_cast<UClass*>(On)->GetAuthoritativeClass(), Function->GetFName(), Before + Is, Node);
		return;
	}
	if (!Of->IsChildOf(AActor::StaticClass()))
	{
		return;
	}
	Name.RemoveFromStart(TEXT("K2_"));
	if (Name == TEXT("DestroyActor") || Name == TEXT("SetLifeSpan"))
	{
		Put(Node, Before + Is + (Name == TEXT("SetLifeSpan") ? TEXT("SetLifeSpan(0);") : TEXT("Destroy();")),
			FString::Printf(TEXT("When an Actor of the match's ends is the match's to say, and %s is this machine's. %s"), *At.Event, *Ends(TEXT("Do this"))));
	}
	else if (Name == TEXT("GetLifeSpan"))
	{
		Put(Node, Before + Is + TEXT("GetLifeSpan();"), FString::Printf(TEXT("The match counts how long an Actor lasts, and %s is this machine's: Get Life Span is 0 here. In Simulated Tick set a variable to it, and read that here."), *At.Event));
	}
	else // Its place, by the ways C++ has too
	{
		Put(Node, Before + Is + Name + TEXT("();"), FString::Printf(TEXT("%s is this machine's, and the Actor's place is the match's: the next frame undoes this. %s"), *At.Event, *Ends(TEXT("Move it"))));
	}
}

// A function or an event of a simulated class's that this machine's graph calls: what changes the match in one simulated
// graphs call too is said here, and any other is this machine's as well
void FPurrShownGraphs::Calls(const UClass* Class, FName Name, const FString& On, const UEdGraphNode* By)
{
	const UClass* Of = Class;
	const UEdGraphNode* In = nullptr;
	while (Of && Of->ClassGeneratedBy && !(In = Owner.Classes.Contains(Of) ? Owner.EntryOf(Of, Name) : nullptr))
	{
		Of = Of->GetSuperClass();
	}
	const UK2Node_Event* Event = Cast<UK2Node_Event>(In);
	const FPurrBlueprints::ERuns Runs = !In ? FPurrBlueprints::ERuns::Match : Event ? Owner.WhoRuns(Of, Event)
		: Owner.Known.Contains({ Of, Name }) ? FPurrBlueprints::ERuns::Match : FPurrBlueprints::ERuns::Machine;
	if (Runs == FPurrBlueprints::ERuns::Match && Of && Purr::IsSimulated(Of))
	{
		Put(By, On + Purr::CodeName(Name.ToString()) + TEXT("();"), FString::Printf(TEXT("%s is this machine's, and what %s changes is the match's: the next frame undoes this. %s"), *At.Event, *Name.ToString(), *Ends(TEXT("Call it"))));
	}
	else if (Runs == FPurrBlueprints::ERuns::Machine)
	{
		Left.Add({ Of, In, Name.ToString(), false });
	}
}
