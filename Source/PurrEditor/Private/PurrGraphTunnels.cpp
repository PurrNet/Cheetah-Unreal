// Collapsed graphs and macros in a simulated graph (notes/unreal/blueprint.md). A wire goes through one as if what's in it were
// drawn in its place, as Blueprint's own compiler has it: a collapsed graph's nodes are read where they are, and a macro's in
// a copy for each node that is one, since two of them share the graph and not what its nodes give

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "EdGraphUtilities.h"
#include "Engine/Blueprint.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_GetArrayItem.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MultiGate.h"
#include "K2Node_TemporaryVariable.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/CompilerResultsLog.h"
#include "PurrNames.h"

using S = UEdGraphSchema_K2;

namespace
{
	struct FInside // A macro node's own copy of its graph
	{
		TObjectPtr<UEdGraph> Graph;
		const UK2Node_Tunnel* Entry = nullptr;
		const UK2Node_Tunnel* Exit = nullptr;
	};
	TMap<const UEdGraphNode*, FInside> Copies;
	TMap<const UEdGraph*, const UK2Node_MacroInstance*> Within; // Which macro node a copy is of
	TUniquePtr<FCompilerResultsLog> Sources; // What each node of a copy was copied from

	const UK2Node_MacroInstance* MacroAround(const UEdGraphNode* Node)
	{
		for (const UObject* At = Node ? Node->GetGraph() : nullptr; At; At = At->GetOuter())
		{
			if (const UK2Node_MacroInstance* Macro = Within.FindRef(Cast<UEdGraph>(At)))
			{
				return Macro;
			}
		}
		return nullptr;
	}

	const FInside& Copy(const UK2Node_MacroInstance* Node, UEdGraph* Graph)
	{
		if (const FInside* Had = Copies.Find(Node))
		{
			return *Had;
		}
		if (!Sources)
		{
			Sources = MakeUnique<FCompilerResultsLog>();
		}
		FInside Inside;
		// In the Blueprint, whose variables and functions a macro of its own reads
		Inside.Graph = FEdGraphUtilities::CloneGraph(Graph, FBlueprintEditorUtils::FindBlueprintForNode(Node), Sources.Get(), true);
		Within.Add(Inside.Graph, Node);
		const TArray<UEdGraphNode*> Nodes(Inside.Graph->Nodes);
		Node->InferWildcards(Nodes);
		for (UEdGraphNode* One : Nodes)
		{
			UK2Node_Tunnel* Tunnel = One && One->GetClass() == UK2Node_Tunnel::StaticClass() ? CastChecked<UK2Node_Tunnel>(One) : nullptr;
			if (Tunnel && Tunnel->bCanHaveInputs)
			{
				Tunnel->InputSinkNode = const_cast<UK2Node_MacroInstance*>(Node);
				Inside.Exit = Tunnel;
			}
			else if (Tunnel)
			{
				Tunnel->OutputSourceNode = const_cast<UK2Node_MacroInstance*>(Node);
				Inside.Entry = Tunnel;
			}
		}
		return Copies.Add(Node, Inside);
	}
}

void FPurrGraphWriter::Forget()
{
	for (const TPair<const UEdGraphNode*, FInside>& Each : Copies)
	{
		Each.Value.Graph->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
		Each.Value.Graph->MarkAsGarbage();
	}
	Copies.Reset();
	Within.Reset();
	Sources.Reset();
}

// The pin a wire goes on from where it comes to the edge of a collapsed graph or a macro, or null for a pin of a node
const UEdGraphPin* FPurrGraphWriter::Through(const UEdGraphPin* Pin)
{
	const UK2Node_Tunnel* Tunnel = Pin ? Cast<UK2Node_Tunnel>(Pin->GetOwningNode()) : nullptr;
	if (!Tunnel)
	{
		return nullptr;
	}
	const bool bIn = Pin->Direction == EGPD_Input;
	const UK2Node_Tunnel* Other = bIn ? Tunnel->InputSinkNode : Tunnel->OutputSourceNode;
	if (const UK2Node_MacroInstance* Macro = Cast<UK2Node_MacroInstance>(Tunnel))
	{
		UEdGraph* Graph = StandardMacro(Macro).IsNone() ? Macro->GetMacroGraph() : nullptr;
		if (!Graph)
		{
			return nullptr; // A loop's: this writer has a form for it (RunMacro)
		}
		const FInside& Inside = Copy(Macro, Graph);
		Other = bIn ? Inside.Entry : Inside.Exit;
	}
	return Other ? Other->FindPin(Pin->PinName, bIn ? EGPD_Output : EGPD_Input) : nullptr;
}

// What a developer drew, for a node of a macro's copy: that node in the macro, or the macro's own where the engine has it
const UEdGraphNode* FPurrGraphWriter::Real(const UEdGraphNode* Node)
{
	while (const UK2Node_MacroInstance* Macro = MacroAround(Node))
	{
		const UEdGraphNode* Drawn = Cast<UEdGraphNode>(Sources->FindSourceObject(static_cast<const UObject*>(Node)));
		if (Drawn && Drawn != Node && !Drawn->GetPackage()->GetName().StartsWith(TEXT("/Engine/")))
		{
			return Drawn;
		}
		Node = Macro;
	}
	return Node;
}

// Its name among all the Blueprint's, the same in each build
FString FPurrGraphWriter::Named(const UEdGraphNode* Node)
{
	const UEdGraph* Graph = Node->GetGraph();
	const UEdGraphNode* Of = Within.FindRef(Graph); // Whose graph it's in: a macro node's copy, or a collapsed graph's
	Of = Of ? Of : Cast<UK2Node_Composite>(Graph->GetOuter());
	return (Of ? Named(Of) : Graph->GetName()) + TEXT("_") + Node->GetName();
}

bool FPurrGraphWriter::InEvents(const UEdGraphNode* Node)
{
	while (const UK2Node_MacroInstance* Macro = MacroAround(Node))
	{
		Node = Macro;
	}
	return FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node)->UbergraphPages.Contains(FBlueprintEditorUtils::GetTopLevelGraph(Node->GetGraph()));
}

// Something a node knows from one time to the next, like whether a Do Once was done: a field of the Actor's in the event graph,
// and a local in a function, whose macros begin again each time it's called
FString FPurrGraphWriter::Remembered(const UEdGraphNode* Node, const FString& What, const FString& Type)
{
	const FString Name = TEXT("Remembers_") + Purr::CodeName(Named(Node) + What);
	if (InEvents(Node))
	{
		Owner.Classes[FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node)->GeneratedClass].Remembers.Add(Name, { Type, Real(Node) });
	}
	else if (!Methods[0].Own.Contains(Name))
	{
		Methods[0].Own.Add(Name);
		Locals.Add(Type + TEXT(" ") + Name + TEXT(";"));
	}
	return Name;
}

// A macro's local variable, as a Do Once's. The event graph's last from one event to the next in Unreal, Persistent or not
FString FPurrGraphWriter::Temporary(const UK2Node_TemporaryVariable* Node)
{
	const UEdGraphPin* Pin = Node->Pins[0];
	const FString Type = TypeName(Pin->PinType);
	if (Type.IsEmpty())
	{
		return Fail(Node, FString::Printf(TEXT("The match can't hold %s, which this keeps."), *S::TypeToText(Pin->PinType).ToString()));
	}
	return Remembered(Node, FString(), Type);
}

// An array's item that's a copy, or what a pure function gives
bool FPurrGraphWriter::IsCopy(const UEdGraphPin* Pin)
{
	const UEdGraphPin* From = Past(Pin);
	const UK2Node_GetArrayItem* Item = From ? Cast<UK2Node_GetArrayItem>(From->GetOwningNode()) : nullptr;
	const UK2Node_CallFunction* Calls = From ? Cast<UK2Node_CallFunction>(From->GetOwningNode()) : nullptr;
	return !From || (Item && !From->PinType.bIsReference) || (Calls && Calls->IsNodePure());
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

// Each time it's come to, another of its outputs runs: in order from Start Index or, with Is Random, any that hasn't
const UEdGraphPin* FPurrGraphWriter::RunGate(const UK2Node_MultiGate* Node, const UEdGraphPin* By, const FStops& Stops)
{
	const FString Done = Remembered(Node, TEXT("_Done"), TEXT("int32"));
	if (By->PinName == TEXT("Reset"))
	{
		Put(Node, Done + TEXT(" = 0;"));
		return nullptr;
	}
	TArray<const UEdGraphPin*> Arms;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction == EGPD_Output && IsExec(Pin))
		{
			Arms.Add(Pin);
		}
	}
	if (Arms.Num() > 31)
	{
		Fail(Node, TEXT("A MultiGate remembers 31 outputs at most, in Unreal too. Give it fewer, or switch on a variable."));
		return nullptr;
	}
	const FString Began = Remembered(Node, TEXT("_Began"), TEXT("bool"));
	const FString Start = In(Node, TEXT("StartIndex")), Loop = In(Node, TEXT("Loop")), Any = In(Node, TEXT("IsRandom"));
	const FString Gate = FString::Printf(TEXT("Gate%d"), ++Made), First = FString::Printf(TEXT("Start%d"), Made);
	const FString All = FString::Printf(TEXT("%d"), (1 << Arms.Num()) - 1), Count = FString::FromInt(Arms.Num());
	const FString Roll = TEXT("Match::RandRange(0, ") + FString::FromInt(Arms.Num() - 1) + TEXT(")");
	Put(Node, TEXT("const int32 ") + First + TEXT(" = ") + Start + TEXT(";"));
	Put(Node, TEXT("int32 ") + Gate + TEXT(" = ") + First + TEXT(";"));
	Put(Node, TEXT("if (") + Began + TEXT(" || ") + First + TEXT(" < 0)")); // Where it starts is asked for once, done or not
	Put(Node, TEXT("{"));
	Depth++;
	if (Loop != TEXT("false"))
	{
		Put(Node, FString::Printf(TEXT("if (%s == %s%s) %s = 0;"), *Done, *All, Loop == TEXT("true") ? TEXT("") : *(TEXT(" && ") + Loop), *Done));
	}
	auto Which = [&Any, &Roll](const FString& Else) { return Any == TEXT("false") ? Else : Any == TEXT("true") ? Roll : Any + TEXT(" ? ") + Roll + TEXT(" : ") + Else; };
	Put(Node, FString::Printf(TEXT("if (%s < 0 || %s >= %s) %s = %s;"), *Gate, *Gate, *Count, *Gate, *Which(TEXT("0"))));
	Put(Node, FString::Printf(TEXT("while (%s != %s && (%s & (1 << %s)) != 0)"), *Done, *All, *Done, *Gate));
	Put(Node, TEXT("{"));
	Depth++;
	Put(Node, Gate + TEXT(" = ") + Which(TEXT("(") + Gate + TEXT(" + 1) % ") + Count) + TEXT(";"));
	Depth--;
	Put(Node, TEXT("}"));
	Put(Node, FString::Printf(TEXT("if (%s == %s) %s = -1;"), *Done, *All, *Gate)); // Each was, and it doesn't Loop
	Depth--;
	Put(Node, TEXT("}"));
	Put(Node, Began + TEXT(" = true;"));
	Put(Node, FString::Printf(TEXT("if (%s >= 0 && %s < %s) %s |= 1 << %s;"), *Gate, *Gate, *Count, *Done, *Gate));
	const TCHAR* Else = TEXT("");
	for (int32 i = 0; i < Arms.Num(); i++)
	{
		if (Next(Arms[i]) && !Stops.Contains(Next(Arms[i])))
		{
			Put(Node, FString::Printf(TEXT("%sif (%s == %d)"), Else, *Gate, i));
			RunBlock(Node, Arms[i], Stops);
			Else = TEXT("else ");
		}
	}
	return nullptr; // What two of them come to is written in each, as with none left nothing after it runs
}
