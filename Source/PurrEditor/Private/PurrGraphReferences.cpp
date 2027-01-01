// What a function is given by reference: a Pass-by-Reference input, and an array it changes, as Unreal hands every array to a
// Blueprint's function by reference. It's a T& in the C++ written, and the call gives the place itself or, of a copy, a local

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_GetArrayItem.h"
#include "K2Node_MakeContainer.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_Select.h"
#include "K2Node_Self.h"
#include "K2Node_SetFieldsInStruct.h"
#include "Kismet/BlueprintMapLibrary.h"
#include "Kismet/BlueprintSetLibrary.h"
#include "Kismet/KismetArrayLibrary.h"

namespace
{
	// A Blueprint's own, where it's first declared
	const UEdGraph* GraphOf(const UFunction* Function)
	{
		const UBlueprint* Of = Cast<UBlueprint>(Function->GetOwnerClass()->ClassGeneratedBy);
		const TObjectPtr<UEdGraph>* Its = Of ? Of->FunctionGraphs.FindByPredicate([Function](const UEdGraph* One) { return One && One->GetFName() == Function->GetFName(); }) : nullptr;
		return Its ? Its->Get() : nullptr;
	}

	const UK2Node_FunctionEntry* EntryOf(const UEdGraph* Graph)
	{
		TArray<UK2Node_FunctionEntry*> Has;
		Graph->GetNodesOfClass(Has);
		return Has.Num() ? Has[0] : nullptr;
	}

	void NodesOf(const UEdGraph* Graph, TArray<const UEdGraphNode*>& All) // With what's collapsed in it
	{
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			All.Add(Node);
			if (const UK2Node_Composite* Whole = Cast<UK2Node_Composite>(Node); Whole && Whole->BoundGraph)
			{
				NodesOf(Whole->BoundGraph, All);
			}
		}
	}
}

bool FPurrGraphWriter::Changes(const FEdGraphPinType& Is)
{
	return Is.bIsReference && !Is.bIsConst;
}

// Whether a node changes what this pin of its is given. A Blueprint's function may, by a ticked input: with bDoes, only where it does
bool FPurrGraphWriter::Changes(const UEdGraphPin* Pin, bool bDoes)
{
	const UEdGraphNode* Node = Pin->GetOwningNode();
	const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node);
	const UFunction* Function = Call ? Call->GetTargetFunction() : nullptr;
	const UClass* Of = Function ? Function->GetOwnerClass() : nullptr;
	if (Of == UBlueprintMapLibrary::StaticClass() || Of == UBlueprintSetLibrary::StaticClass() || Of == UKismetArrayLibrary::StaticClass())
	{
		// Whose pins don't say that they change it: a map's and a set's, and before Unreal 5.7 an array's
		const FString Name = Function->GetName();
		const bool bTarget = Pin->PinName == TEXT("TargetMap") || Pin->PinName == TEXT("TargetSet") || Pin->PinName == TEXT("TargetArray");
		return bTarget && !Function->HasAnyFunctionFlags(FUNC_BlueprintPure) && !Name.EndsWith(TEXT("_Keys")) && !Name.EndsWith(TEXT("_Values"));
	}
	return Of && Of->ClassGeneratedBy ? (bDoes ? DoesChange(Function, Pin->PinName) : ByReference(Function, Pin->PinName)) : Changes(Pin->PinType) && StandardMacro(Node).IsNone();
}

// Whether a function's graph changes what `Input`, a pin of its entry, is given
bool FPurrGraphWriter::IsChanged(const UEdGraphPin* Input, bool bDoes)
{
	static TSet<const UEdGraphPin*> Looking; // A function that calls itself, or two that call each other, are asked once
	if (Looking.Contains(Input))
	{
		return false;
	}
	Looking.Add(Input);
	TArray<const UEdGraphNode*> All;
	NodesOf(Input->GetOwningNode()->GetGraph(), All);
	bool bIs = false;
	for (int32 i = 0; i < All.Num() && !bIs; i++)
	{
		for (const UEdGraphPin* Pin : All[i]->Pins)
		{
			if (Pin->Direction != EGPD_Input || Pin->LinkedTo.IsEmpty() || Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
			{
				continue;
			}
			const UEdGraphPin* From = Past(Pin);
			while (From && From != Input)
			{
				const UK2Node_GetArrayItem* Item = Cast<UK2Node_GetArrayItem>(From->GetOwningNode()); // By reference
				const UK2Node_SetFieldsInStruct* Sets = Cast<UK2Node_SetFieldsInStruct>(From->GetOwningNode());
				From = Item && From->PinType.bIsReference ? Past(Item->GetTargetArrayPin()) : Sets ? Past(Sets->FindPin(TEXT("StructRef"), EGPD_Input)) : nullptr;
			}
			if (From && Changes(Pin, bDoes))
			{
				bIs = true;
				break;
			}
		}
	}
	Looking.Remove(Input);
	return bIs;
}

// Where a function is first declared: a parent's, or an interface's
const UFunction* FPurrGraphWriter::Declared(const UFunction* Function)
{
	if (const UClass* Face = FaceOf(Function))
	{
		const UFunction* Its = Face->FindFunctionByName(Function->GetFName());
		Function = Its ? Its : Function;
	}
	while (Function->GetSuperFunction())
	{
		Function = Function->GetSuperFunction();
	}
	return Function;
}

// Whether calling it changes the very thing its input is given
bool FPurrGraphWriter::DoesChange(const UFunction* Function, FName Name)
{
	const UFunction* First = Declared(Function);
	const UEdGraph* Graph = GraphOf(First);
	const UK2Node_FunctionEntry* Entry = Graph ? EntryOf(Graph) : nullptr;
	const UEdGraphPin* Input = Entry ? Entry->FindPin(Name, EGPD_Output) : nullptr;
	return ByReference(First, Name) && (!Input || IsChanged(Input, true));
}

// Said where the function is first declared, which each that overrides it follows
bool FPurrGraphWriter::ByReference(const UFunction* Function, FName Name)
{
	Function = Declared(Function);
	if (!Function->GetOwnerClass()->ClassGeneratedBy)
	{
		const FProperty* Its = Function->FindPropertyByName(Name);
		return Its && Its->HasAllPropertyFlags(CPF_OutParm | CPF_ReferenceParm) && !Its->HasAnyPropertyFlags(CPF_ConstParm);
	}
	const UEdGraph* Graph = GraphOf(Function);
	const UK2Node_FunctionEntry* Entry = Graph ? EntryOf(Graph) : nullptr;
	const UEdGraphPin* Input = Entry ? Entry->FindPin(Name, EGPD_Output) : nullptr;
	if (!Input || Input->PinType.bIsConst || !(Input->PinType.bIsReference || Input->PinType.IsArray()))
	{
		return false; // An event of its own has a copy
	}
	// One that only reads isn't to count as changing what it's given, which only the match may
	return (Input->PinType.bIsReference && !Function->HasAnyFunctionFlags(FUNC_BlueprintPure | FUNC_Const)) || IsChanged(Input);
}

// An array's item that's a copy, or what a pure function or a node like Make Array gives
bool FPurrGraphWriter::IsCopy(const UEdGraphPin* Pin)
{
	const UEdGraphPin* From = Past(Pin);
	if (!From)
	{
		return true;
	}
	const UEdGraphNode* Of = From->GetOwningNode();
	const UK2Node_CallFunction* Calls = Cast<UK2Node_CallFunction>(Of);
	return (Of->IsA<UK2Node_GetArrayItem>() && !From->PinType.bIsReference) || (Calls && Calls->IsNodePure()) || Of->IsA<UK2Node_MakeContainer>()
		|| Of->IsA<UK2Node_MakeStruct>() || Of->IsA<UK2Node_Select>() || Of->IsA<UK2Node_Self>() || Of->IsA<UK2Node_DynamicCast>();
}

// What a node changes by reference. A copy is changed in a local, as in Unreal
FString FPurrGraphWriter::Place(const UEdGraphPin* Pin)
{
	if (!IsCopy(Pin))
	{
		return In(Pin);
	}
	const FString Is = In(Pin), Name = Keep(Pin);
	Put(Pin->GetOwningNode(), Name + TEXT(" = ") + Is + TEXT(";"));
	return Name;
}
