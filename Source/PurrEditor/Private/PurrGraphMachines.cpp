// A State Machine node as the TStateMachine C++ declares (notes/state-machines.md): the machine a static of the class,
// each wired state's pin a method of its own, and the node where it runs Machine.Run(this)

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_CallFunction.h"
#include "K2Node_StateMachine.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/ScopeExit.h"
#include "PurrNames.h"

using S = UEdGraphSchema_K2;

void FPurrGraphWriter::RunMachine(const UK2Node_StateMachine* Node)
{
	if (Owner.InMachines.Contains(Node))
	{
		Fail(Node, TEXT("A state's pin comes back to its own State Machine node, which would run the state again in itself without end. End the state's nodes before it."));
		return;
	}
	const FString Name = Purr::CodeName(Node->MachineName.ToString());
	Put(Node, Name + TEXT(".Run(this);"));
	bool bHad = false;
	Owner.Machines.Add(Node, &bHad);
	if (bHad)
	{
		return;
	}
	const UEdGraphPin* State = Node->FindPin(UK2Node_StateMachine::PN_State);
	const UEdGraphPin* From = State ? Past(State) : nullptr;
	const UK2Node_VariableGet* Get = From ? Cast<UK2Node_VariableGet>(From->GetOwningNode()) : nullptr;
	const UEdGraphPin* Target = Get ? Get->FindPin(S::PN_Self) : nullptr;
	if (!Get || Get->VariableReference.IsLocalScope() || (Target && Past(Target)))
	{
		Fail(Node, TEXT("Wire State from a Get of one of this Blueprint's own variables: the state is the Actor's, which setting it changes."));
		return;
	}
	const FString Type = TypeName(State->PinType);
	if (Type.IsEmpty() || !Node->Enum)
	{
		Fail(Node, TEXT("The state is a variable of a C++ enum, UENUM(BlueprintType): the match has no Blueprint enums."));
		return;
	}
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node);
	const UClass* Class = Blueprint->GeneratedClass;
	FPurrBlueprints::FWritten* Written = Owner.Classes.Find(Class);
	if (!Written)
	{
		return; // Its Blueprint isn't one being written
	}
	// The machine is declared on this Blueprint's class, over a field of the class's own that the match keeps
	const int32 Own = FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, Get->GetVarName());
	if (Own == INDEX_NONE || (Blueprint->NewVariables[Own].PropertyFlags & CPF_Transient))
	{
		Fail(Node, Own == INDEX_NONE ? FString::Printf(TEXT("%s isn't a variable of this Blueprint's own: wire State from one it declares, or put the State Machine node in the Blueprint that declares it."), *Get->GetVarNameString())
			: FString::Printf(TEXT("%s is Transient, which the match doesn't keep: untick Transient in its Details."), *Get->GetVarNameString()));
		return;
	}
	FString Declared = FString::Printf(TEXT("static inline const TStateMachine<%s, %s> %s = TStateMachine(&ThisClass::%s)"), *Purr::CodeName(*Class), *Type, *Name,
		*Purr::CodeName(Get->GetVarNameString()));
	TArray<FLine> Parts;
	Owner.InMachines.Push(Node);
	ON_SCOPE_EXIT { Owner.InMachines.Pop(); };
	for (const FString& Each : Node->States())
	{
		FString Its;
		bool bAny = false;
		for (const TCHAR* Part : { TEXT("Enter"), TEXT("Simulate"), TEXT("Exit") })
		{
			const UEdGraphPin* Pin = Node->PartPin(Each, Part);
			if (!Pin || !Next(Pin))
			{
				Its += TEXT(", nullptr");
				continue;
			}
			const FString Method = FString::Printf(TEXT("%s_%s_%s"), *Name, *Purr::CodeName(Each), Part);
			Parts.Append(FPurrGraphWriter(Owner).StatePart(Node, Pin, TEXT("void ") + Method));
			Its += TEXT(", &ThisClass::") + Method;
			bAny = true;
		}
		if (bAny)
		{
			Declared += FString::Printf(TEXT(".State(%s::%s%s)"), *Type, *Each, *Its);
		}
	}
	if (Parts.IsEmpty())
	{
		Fail(Node, TEXT("Wire the pin of a state: a machine with none does nothing."));
		return;
	}
	FPurrBlueprints::FMethod Machine = { Node->MachineName, { { Declared + TEXT(";"), Node } } };
	Machine.Lines.Append(Parts);
	Written->Methods.Add(MoveTemp(Machine));
}

TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::StatePart(const UEdGraphNode* Node, const UEdGraphPin* Exec, const FString& Head)
{
	bState = true;
	Run(Exec, {});
	const TArray<FLine> After = Finish();
	TArray<FLine> All;
	All.Add({ Head + TEXT("()"), Node });
	All.Add({ TEXT("{"), Node });
	for (const FString& Local : Locals)
	{
		All.Add({ TEXT("	") + Local, Node });
	}
	All.Append(Lines);
	All.Add({ TEXT("}"), Node });
	All.Append(After);
	return All;
}

FString FPurrGraphWriter::MachineCall(const UK2Node_CallFunction* Node)
{
	const UEdGraphPin* Pin = Node->FindPin(TEXT("Machine"));
	if (Pin && Pin->LinkedTo.Num())
	{
		return Fail(Node, TEXT("Type the machine's name in Machine, with no wire to it: the match's build reads it."));
	}
	const FName Said = Pin && !Pin->DefaultValue.IsEmpty() ? FName(*Pin->DefaultValue) : NAME_None;
	TArray<UK2Node_StateMachine*> All;
	FBlueprintEditorUtils::GetAllNodesOfClass(FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node), All);
	const UK2Node_StateMachine* Found = nullptr;
	for (const UK2Node_StateMachine* Each : All)
	{
		if (Said.IsNone() ? All.Num() == 1 : Each->MachineName == Said)
		{
			Found = Each;
		}
	}
	if (!Found)
	{
		return Fail(Node, Said.IsNone() ? (All.IsEmpty() ? FString(TEXT("This Blueprint has no State Machine node. Add one, and run it from a simulated graph."))
				: FString(TEXT("This Blueprint has several State Machine nodes: type the Machine Name of one in Machine.")))
			: FString::Printf(TEXT("This Blueprint has no State Machine node named %s: Machine is a node's Machine Name, in its Details."), *Said.ToString()));
	}
	Owner.MachineCalls.Add({ Node, Found }); // Checked once every graph is written: is that node run anywhere?
	const FString Name = Purr::CodeName(Found->MachineName.ToString());
	return Node->GetTargetFunction()->GetFName() == TEXT("RestartStateMachine") ? Name + TEXT(".Restart(this)") : Name + TEXT(".TicksIn(this)");
}
