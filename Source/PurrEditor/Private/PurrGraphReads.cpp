// What a part of an event graph reads of nodes it doesn't run: another event's, or, of what a Timeline's pin or a state's of a
// State Machine node runs, those that ran before it. As in Unreal, what a node gave is there until
// it runs again, so it's a field of the class's, set where the node runs. Which ones are is known before any graph is written

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_GetDataTableRow.h"
#include "K2Node_ForEachElementInEnum.h"
#include "K2Node_MapForEach.h"
#include "K2Node_MatchCommand.h"
#include "K2Node_MatchEvent.h"
#include "K2Node_PacketEvent.h"
#include "K2Node_SetFieldsInStruct.h"
#include "K2Node_SetForEach.h"
#include "K2Node_StateMachine.h"
#include "K2Node_Timeline.h"
#include "K2Node_VariableSet.h"
#include "PurrNames.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

bool FPurrGraphWriter::IsRun(const UEdGraphNode* Node)
{
	return Node->Pins.ContainsByPredicate([](const UEdGraphPin* One) { return IsExec(One); });
}

// The nodes a pin's wire runs, added to Runs, and the pins of others that those read, to Reads. What a State Machine node's
// states and a Timeline's own pins run is walked from there. Body: a loop's, left out, and what the rest reads of that loop is in Reads
void FPurrGraphWriter::Walk(const UEdGraphPin* Exec, TSet<const UEdGraphNode*>& Runs, TSet<const UEdGraphPin*>& Reads, const UEdGraphPin* Body)
{
	TArray<const UEdGraphPin*> Open = { Exec }, Takes;
	auto Has = [&Takes](const UEdGraphNode* Node)
	{
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction == EGPD_Input && !IsExec(Pin))
			{
				Takes.Add(Pin);
			}
		}
	};
	while (Open.Num())
	{
		const UEdGraphPin* To = Next(Open.Pop());
		const UEdGraphNode* Node = To ? To->GetOwningNode() : nullptr;
		bool bHad = !Node;
		if (Node)
		{
			Runs.Add(Node, &bHad);
		}
		if (bHad)
		{
			continue;
		}
		Has(Node);
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction == EGPD_Output && IsExec(Pin) && Pin != Body && !Node->IsA<UK2Node_Timeline>() && (!Node->IsA<UK2Node_StateMachine>() || Pin->PinName == S::PN_Then))
			{
				Open.Add(Pin);
			}
		}
	}
	TSet<const UEdGraphNode*> Seen;
	while (Takes.Num())
	{
		const UEdGraphPin* From = Past(Takes.Pop());
		while (From && From->ParentPin)
		{
			From = From->ParentPin;
		}
		if (!From || From->PinType.PinCategory == S::PC_Delegate)
		{
			continue;
		}
		const UEdGraphNode* Node = From->GetOwningNode();
		if (const UEdGraphPin* On = Through(From))
		{
			Takes.Add(On);
		}
		else if (Node->IsA<UK2Node_VariableSet>() || Node->IsA<UK2Node_SetFieldsInStruct>()) // They give the variable they set
		{
			if (const UEdGraphPin* Of = Node->FindPin(Node->IsA<UK2Node_VariableSet>() ? S::PN_Self : FName(TEXT("StructRef")), EGPD_Input))
			{
				Takes.Add(Of);
			}
		}
		else if (!IsRun(Node))
		{
			bool bHad = false;
			Seen.Add(Node, &bHad);
			if (!bHad)
			{
				Has(Node);
			}
		}
		else if ((!Runs.Contains(Node) || (Body && Node == Body->GetOwningNode())) && !Node->IsA<UK2Node_Timeline>())
		{
			Reads.Add(From);
		}
	}
}

// Its type in the match, empty once said that there's none
FString FPurrGraphWriter::KeptType(const UEdGraphPin* Pin)
{
	const FString Type = TypeName(Pin->PinType);
	if (Type.IsEmpty())
	{
		Fail(Pin->GetOwningNode(), FString::Printf(TEXT("The match can't hold what '%s' gives, %s."), *Pin->GetDisplayName().ToString(), *S::TypeToText(Pin->PinType).ToString()));
	}
	return Type;
}

FString FPurrGraphWriter::Stored(const UEdGraphPin* Pin, const FString& Type)
{
	return Remembered(Pin->GetOwningNode(), TEXT("_") + Pin->PinName.ToString(), Type);
}

// What a node gave that this method didn't run
FString FPurrGraphWriter::Before(const UEdGraphPin* Pin)
{
	const UEdGraphNode* Node = Pin->GetOwningNode();
	const FString Name = Pin->GetDisplayName().ToString();
	if (!InEvents(Node))
	{
		// A function has it as long as it runs, and a state's part is a method of its own
		return !bApart ? Keep(Pin) : Fail(Node, FString::Printf(TEXT("A state's pin runs in a method of its own, which doesn't have '%s'. Set a variable to it before the State Machine node, and read that."), *Name));
	}
	if (const UK2Node_MatchEvent* Is = Cast<UK2Node_MatchEvent>(Node); Is && Is->Hears == EMatchHeard::Input)
	{
		return Fail(Node, TEXT("What reads its Input runs in other ticks too, each with an input of its own. Set a variable to the part of Input you need, and read the variable there."));
	}
	if (Node->IsA<UK2Node_PacketEvent>())
	{
		return Fail(Node, FString::Printf(TEXT("A packet is outside the match and only some machines have it, so a simulated graph can't read its '%s'. What the match should have, a player sends it: wire a Custom Event to a Match Command node, and call that event here."), *Name));
	}
	if (IsLoop(Node))
	{
		return Looped(Node, Pin);
	}
	if (!Node->IsA<UK2Node_CallFunction>() && !Node->IsA<UK2Node_DynamicCast>() && !Node->IsA<UK2Node_GetDataTableRow>() && !Node->IsA<UK2Node_Event>() && !Node->IsA<UK2Node_MatchEvent>() && !Node->IsA<UK2Node_MatchCommand>())
	{
		return CantUse(Node);
	}
	const FString Type = KeptType(Pin);
	Owner.Reads.Add(Pin); // One this very method runs further on stores it there, for the next time
	Owner.Wants.Add(Pin);
	return Type.IsEmpty() ? FString(TEXT("0")) : Stored(Pin, Type);
}

bool FPurrGraphWriter::IsLoop(const UEdGraphNode* Node)
{
	return !StandardMacro(Node).IsNone() || Node->IsA<UK2Node_MapForEach>() || Node->IsA<UK2Node_SetForEach>() || Node->IsA<UK2Node_ForEachElementInEnum>();
}

bool FPurrGraphWriter::GoesThrough(const UEdGraphNode* Node, const UEdGraphPin*& Array, const UEdGraphPin*& Item, const UEdGraphPin*& Index)
{
	const FName Macro = StandardMacro(Node);
	const bool bBack = Macro == TEXT("ReverseForEachLoop");
	if (!bBack && Macro != TEXT("ForEachLoop") && Macro != TEXT("ForEachLoopWithBreak"))
	{
		return false;
	}
	Array = Node->FindPin(TEXT("Array"), EGPD_Input);
	Item = Node->FindPin(bBack ? TEXT("ArrayElement") : TEXT("Array Element"), EGPD_Output);
	Index = Node->FindPin(bBack ? TEXT("ArrayIndex") : TEXT("Array Index"), EGPD_Output);
	return true;
}

bool FPurrGraphWriter::ReadAfter(const UEdGraphPin* Body, TConstArrayView<const UEdGraphPin*> Any) const
{
	TSet<const UEdGraphNode*> Runs;
	TSet<const UEdGraphPin*> Reads;
	if (Body)
	{
		Walk(Root, Runs, Reads, Body);
	}
	return Any.ContainsByPredicate([&Reads](const UEdGraphPin* One) { return Reads.Contains(One); });
}

void FPurrGraphWriter::KeepRound(const UEdGraphPin* Gives, const FString& Name, bool bAfter)
{
	Kept.Add(Gives, Name);
	if (bAfter)
	{
		Held.Add(Name);
		Use(Name, Gives);
	}
	else
	{
		Methods[Current].Own.Add(Name);
	}
}

// As in Unreal, an array's Element is what's at the last Index now
FString FPurrGraphWriter::Looped(const UEdGraphNode* Node, const UEdGraphPin* Gives)
{
	const UEdGraphPin *Array, *Item, *Index;
	const FString* At = GoesThrough(Node, Array, Item, Index) && Gives == Item ? Kept.Find(Index) : nullptr;
	return At ? FString::Printf(TEXT("%s[%s]"), *Wrapped(Looped(Array)), *Use(*At, Index))
		: Fail(Node, FString::Printf(TEXT("'%s' is there while this loop's own body runs. Set a variable to it in the loop, and read that."), *Gives->GetDisplayName().ToString()));
}

// An event, which has what it's handed while it runs. What others read of it is stored first
void FPurrGraphWriter::Begin(const UEdGraphNode* Node)
{
	Ran.Add(Node);
	Owner.Ran.Add(Node);
	const UK2Node_MatchEvent* Heard = Cast<UK2Node_MatchEvent>(Node);
	for (const UEdGraphPin* Pin : Heard && Heard->Hears == EMatchHeard::Input ? TArray<UEdGraphPin*>() : Node->Pins)
	{
		const FString Type = Owner.Reads.Contains(Pin) ? KeptType(Pin) : FString();
		if (!Type.IsEmpty())
		{
			const FString* Named = Kept.Find(Pin);
			Put(Node, Stored(Pin, Type) + TEXT(" = ") + (Named ? *Named : Purr::CodeName(Pin->PinName.ToString())) + TEXT(";"));
			Owner.Gave.Add(Pin);
		}
	}
}
