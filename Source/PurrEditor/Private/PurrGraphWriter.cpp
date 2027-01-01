// What runs of a simulated graph, as statements of simulated C++

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_AssignmentStatement.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_ForEachElementInEnum.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_GetDataTableRow.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MapForEach.h"
#include "K2Node_MultiGate.h"
#include "K2Node_SetFieldsInStruct.h"
#include "K2Node_SetForEach.h"
#include "K2Node_MatchCommand.h"
#include "K2Node_MatchEvent.h"
#include "K2Node_CopyMatchField.h"
#include "K2Node_MatchResult.h"
#include "K2Node_MatchViewCall.h"
#include "K2Node_StateMachine.h"
#include "K2Node_SwitchEnum.h"
#include "K2Node_SwitchInteger.h"
#include "K2Node_SwitchName.h"
#include "K2Node_SwitchString.h"
#include "K2Node_Timeline.h"
#include "K2Node_VariableSet.h"
#include "K2Node_VariableSetRef.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/ScopeExit.h"
#include "PurrGraphForms.h"
#include "PurrNames.h"
#include "PurrNodes.h"
#include "UObject/SoftObjectPath.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

namespace
{
	const UEdGraphPin* FindOut(const UEdGraphNode* Node, const TCHAR* Name)
	{
		return Node->FindPin(FName(Name), EGPD_Output);
	}

}

FName FPurrGraphWriter::StandardMacro(const UEdGraphNode* Node)
{
	static const TSet<FName> Forms = { TEXT("ForLoop"), TEXT("ForLoopWithBreak"), TEXT("ForEachLoop"), TEXT("ForEachLoopWithBreak"), TEXT("ReverseForEachLoop"), TEXT("WhileLoop"), TEXT("IsValid") };
	const UK2Node_MacroInstance* Macro = Cast<UK2Node_MacroInstance>(Node);
	const UEdGraph* Graph = Macro ? Macro->GetMacroGraph() : nullptr;
	return Graph && Graph->GetOutermost()->GetName() == TEXT("/Engine/EditorBlueprintResources/StandardMacros") && Forms.Contains(Graph->GetFName()) ? Graph->GetFName() : NAME_None;
}

void FPurrGraphWriter::Put(const UEdGraphNode* Node, const FString& Text)
{
	if (Lines.Num() > 5000 && !bTangled)
	{
		bTangled = true;
		Fail(Node, TEXT("This graph's branches meet again in too many ways to be written out. Move what they share into a function."));
	}
	Lines.Add({ FString::ChrN(Depth, TEXT('\t')) + Text, Real(Node) });
	Told.Add(Node);
}

FString FPurrGraphWriter::Fail(const UEdGraphNode* Node, const FString& Why)
{
	Owner.Fail(Node, Why);
	Told.Add(Node);
	return TEXT("0");
}

void FPurrGraphWriter::Because(const UEdGraphNode* Node, const FString& Why)
{
	Put(Node, TEXT("// ") + Why);
}

void FPurrGraphWriter::Lost(const UEdGraphNode* Node)
{
	Put(Node, LeftOut);
}

// The wires from here on that this writer never followed: said on the node one comes to, or where that is in the match by
// another, on the node it comes from
void FPurrGraphWriter::Missed(const UEdGraphPin* Exec)
{
	TArray<const UEdGraphPin*> Open = { Exec };
	TSet<const UEdGraphNode*> Been;
	while (Open.Num() && !Owner.bFailed) // A node with an error may well not go on
	{
		const UEdGraphPin* const By = Open.Pop();
		const UEdGraphPin* const To = Next(By);
		const UEdGraphNode* const Node = To ? To->GetOwningNode() : nullptr;
		if (!Node)
		{
			continue;
		}
		if (!Followed.Contains(By))
		{
			Lost(Ran.Contains(Node) ? By->GetOwningNode() : Node);
			continue;
		}
		// What's wired to a Timeline's own pins is of its class's tick, and a Break and a Reset end there
		if (Node->IsA<UK2Node_Timeline>() || IsBreak(To) || (Node->IsA<UK2Node_MultiGate>() && To->PinName == TEXT("Reset")) || Been.Contains(Node))
		{
			continue;
		}
		Been.Add(Node);
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction == EGPD_Output && IsExec(Pin) && (!Node->IsA<UK2Node_StateMachine>() || Pin->PinName == S::PN_Then)) // A state's is its machine's
			{
				Open.Add(Pin);
			}
		}
	}
}

FString FPurrGraphWriter::Keep(const UEdGraphPin* Pin)
{
	if (const FString* Had = Kept.Find(Pin))
	{
		return Use(*Had, Pin);
	}
	const FString Type = KeptType(Pin);
	if (Owner.Reads.Contains(Pin) && !Type.IsEmpty())
	{
		Owner.Gave.Add(Pin);
		return Stored(Pin, Type);
	}
	const FString Name = FString::Printf(TEXT("Kept%d"), ++Made);
	if (!Type.IsEmpty())
	{
		Held.Add(Name);
	}
	Kept.Add(Pin, Name);
	return Use(Name, Pin);
}

const UEdGraphPin* FPurrGraphWriter::Next(const UEdGraphPin* Exec)
{
	return Past(Exec);
}

const UEdGraphPin* FPurrGraphWriter::Follow(const UEdGraphPin* Exec)
{
	const UEdGraphPin* To = Next(Exec);
	if (To)
	{
		Coming.FindOrAdd(To).Add(Exec);
	}
	return To;
}

bool FPurrGraphWriter::IsBreak(const UEdGraphPin* Pin)
{
	const UEdGraphNode* Node = Pin->GetOwningNode();
	return (Cast<UK2Node_MacroInstance>(Node) && Pin->PinName == TEXT("Break")) || ((Cast<UK2Node_MapForEach>(Node) || Cast<UK2Node_SetForEach>(Node)) && Pin->PinName == TEXT("BreakPin"));
}

// The ways on from a node once it's done: a loop's is its end alone, as its body comes back to it
TArray<const UEdGraphPin*> FPurrGraphWriter::Ways(const UEdGraphNode* Node)
{
	for (const TCHAR* Name : { TEXT("Completed"), TEXT("CompletedPin") })
	{
		if (const UEdGraphPin* Completed = FindOut(Node, Name))
		{
			return { Completed };
		}
	}
	if (Node->IsA<UK2Node_ForEachElementInEnum>())
	{
		return { FindOut(Node, TEXT("then")) };
	}
	TArray<const UEdGraphPin*> All;
	if (IsDelay(Node) || Node->IsA<UK2Node_Timeline>()) // What's after one isn't after what the rest comes to
	{
		return All;
	}
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction == EGPD_Output && IsExec(Pin))
		{
			All.Add(Pin);
		}
	}
	if (Cast<UK2Node_ExecutionSequence>(Node) && !Cast<UK2Node_MultiGate>(Node)) // One after another: how it ends is how its last does
	{
		while (All.Num() > 1 && !Next(All.Last()))
		{
			All.Pop();
		}
		return { All.Last() };
	}
	const UK2Node_Switch* Switch = Cast<UK2Node_Switch>(Node);
	if (Cast<UK2Node_MultiGate>(Node) || (Switch && !Cast<UK2Node_SwitchEnum>(Node) && !Switch->GetDefaultPin()))
	{
		All.Add(nullptr); // None of them may be the one, and then nothing after it runs
	}
	return All;
}

// The first node every way through these arms comes to, if there is one: what comes after them all
const UEdGraphPin* FPurrGraphWriter::Join(TConstArrayView<const UEdGraphPin*> Arms)
{
	auto On = [](const UEdGraphPin* To) { return To && !IsBreak(To) ? Ways(To->GetOwningNode()) : TArray<const UEdGraphPin*>(); }; // A Break is a way's end
	TArray<const UEdGraphPin*> Found;
	if (const UEdGraphPin* First = Next(Arms[0]))
	{
		Found.Add(First);
	}
	for (int32 i = 0; i < Found.Num(); i++)
	{
		for (const UEdGraphPin* Way : On(Found[i]))
		{
			if (const UEdGraphPin* To = Next(Way))
			{
				Found.AddUnique(To);
			}
		}
	}
	for (const UEdGraphPin* Meet : Found)
	{
		TArray<const UEdGraphPin*> Open(Arms.GetData(), Arms.Num());
		TSet<const UEdGraphPin*> Seen;
		bool bAll = true;
		while (bAll && Open.Num())
		{
			const UEdGraphPin* To = Next(Open.Pop());
			if (To == Meet)
			{
				continue;
			}
			const TArray<const UEdGraphPin*> Further = On(To);
			bAll = Further.Num() > 0; // Else a way ends before it comes there
			bool bHad = false;
			Seen.Add(To, &bHad);
			if (!bHad)
			{
				Open.Append(Further);
			}
		}
		if (bAll)
		{
			return Meet;
		}
	}
	return nullptr;
}

void FPurrGraphWriter::RunBlock(const UEdGraphNode* Node, const UEdGraphPin* Exec, const FStops& Stops)
{
	Put(Node, TEXT("{"));
	Depth++;
	Run(Exec, Stops);
	Depth--;
	Put(Node, TEXT("}"));
}

// A loop's body: `First`, what's wired to it, and the way out where its Break is. As in Unreal, a turn that breaks it is
// finished: a Sequence in it goes on to its other pins
void FPurrGraphWriter::RunBody(const UEdGraphNode* Node, const UEdGraphPin* Body, const FString& First)
{
	const FString Stop = Breaks.FindRef(Node);
	Put(Node, TEXT("{"));
	Depth++;
	if (!First.IsEmpty())
	{
		Put(Node, First);
	}
	if (!Stop.IsEmpty())
	{
		Put(Node, TEXT("bool ") + Stop + TEXT(" = false;"));
	}
	Run(Body, {});
	if (!Stop.IsEmpty())
	{
		Put(Node, TEXT("if (") + Stop + TEXT(") break;"));
		Breaks.Remove(Node);
	}
	Depth--;
	Put(Node, TEXT("}"));
	for (const UEdGraphPin* Pin : Node->Pins) // Its own locals are over with it
	{
		if (const FString* Had = Kept.Find(Pin); Had && !Held.Contains(*Had))
		{
			Kept.Remove(Pin);
		}
	}
}

const UEdGraphPin* FPurrGraphWriter::RunChoice(const UEdGraphNode* Node, const FString& Test, const UEdGraphPin* Then, const UEdGraphPin* Else, const FStops& Stops)
{
	const UEdGraphPin* Arms[] = { Then, Else };
	const UEdGraphPin* Meet = Join(Arms);
	FStops Until = Stops;
	if (Meet)
	{
		Until.Add(Meet);
	}
	const UEdGraphPin* Other = Next(Else);
	Put(Node, TEXT("if (") + Test + TEXT(")"));
	RunBlock(Node, Then, Until);
	if (Other && !Until.Contains(Other))
	{
		Put(Node, TEXT("else"));
		RunBlock(Node, Else, Until);
	}
	else
	{
		Follow(Else);
	}
	return Meet;
}

// What a loop reads each time round is an expression: a call run as a line ahead of it would run once
const TCHAR* const FPurrGraphWriter::EachTime = TEXT("A pure function with more than one output can't be read each time round a loop. Set a variable to it before the loop and at the end of its body, and wire that.");

const UEdGraphPin* FPurrGraphWriter::RunMacro(const UEdGraphNode* Node, const FStops& Stops)
{
	const FName Macro = StandardMacro(Node);
	if (Macro == TEXT("IsValid"))
	{
		return RunChoice(Node, TEXT("IsValid(") + In(Node, TEXT("InputObject")) + TEXT(")"), FindOut(Node, TEXT("Is Valid")), FindOut(Node, TEXT("Is Not Valid")), Stops);
	}
	const UEdGraphPin* Body = FindOut(Node, TEXT("LoopBody"));
	const FString Count = FString::Printf(TEXT("Index%d"), ++Made);
	const FString One = FString::Printf(TEXT("Item%d"), Made);
	FString First; // Of the body: what it goes round with
	if (const UEdGraphPin* Break = Node->FindPin(TEXT("Break"), EGPD_Input); Break && Break->LinkedTo.Num())
	{
		Breaks.Add(Node, FString::Printf(TEXT("Stop%d"), Made));
	}
	if (Macro == TEXT("ForLoop") || Macro == TEXT("ForLoopWithBreak"))
	{
		const FString Low = In(Node, TEXT("FirstIndex"));
		const int32 Ahead = Lines.Num();
		const FString High = In(Node, TEXT("LastIndex"));
		if (Lines.Num() != Ahead)
		{
			Fail(Node, EachTime);
		}
		const UEdGraphPin* Index = FindOut(Node, TEXT("Index"));
		const bool bAfter = ReadAfter(Body, { Index }); // Then it's where it broke, or one past the last
		KeepRound(Index, Count, bAfter);
		if (bAfter)
		{
			Put(Node, FString::Printf(TEXT("%s = %s;"), *Count, *Low));
		}
		Put(Node, FString::Printf(TEXT("for (%s; %s <= %s; %s++)"), bAfter ? TEXT("") : *FString::Printf(TEXT("int32 %s = %s"), *Count, *Low), *Count, *High, *Count));
	}
	else if (Macro == TEXT("WhileLoop"))
	{
		const int32 Ahead = Lines.Num();
		const FString Condition = In(Node, TEXT("Condition"));
		if (Lines.Num() != Ahead)
		{
			Fail(Node, EachTime);
		}
		Put(Node, TEXT("while (") + Condition + TEXT(")"));
	}
	else if (Macro == TEXT("ForEachLoop") || Macro == TEXT("ForEachLoopWithBreak") || Macro == TEXT("ReverseForEachLoop"))
	{
		const bool bBack = Macro == TEXT("ReverseForEachLoop");
		const UEdGraphPin *Array, *Item, *Index;
		GoesThrough(Node, Array, Item, Index);
		const UEdGraphPin* From = Past(Array);
		const UK2Node_CallFunction* All = From ? Cast<UK2Node_CallFunction>(From->GetOwningNode()) : nullptr;
		const bool bAfter = ReadAfter(Body, { Item, Index }); // Then it's the last it came to, 0 for none
		if (All && All->FunctionReference.GetMemberName() == TEXT("MatchFindAll"))
		{
			const UEdGraphPin* Chosen = All->FindPin(TEXT("Class"));
			const UClass* Class = Past(Chosen) ? nullptr : Cast<UClass>(Chosen->DefaultObject);
			if (!Class || Index->LinkedTo.Num() || bBack)
			{
				Fail(Class ? Node : All, bBack && Class ? TEXT("What Match Find All finds is gone through one way. Use For Each Loop.") : Class ? TEXT("What Match Find All finds has no Array Index. Count in a variable.") : TEXT("Match Find All's Class is chosen on the node itself, with no wire to it."));
				return nullptr;
			}
			const FString Name = NameOf(Class), Each = bAfter ? FString::Printf(TEXT("Each%d"), Made) : One;
			KeepRound(Item, One, bAfter);
			if (bAfter)
			{
				Put(Node, One + TEXT(" = nullptr;"));
				First = One + TEXT(" = ") + Each + TEXT(";");
			}
			Put(Node, FString::Printf(TEXT("for (%s* %s : Match::FindAll<%s>())"), *Name, *Each, *Name));
		}
		else
		{
			const FString Each = bAfter ? FString::Printf(TEXT("Each%d"), Made) : Count, Is = Looped(Array);
			KeepRound(Item, One, false);
			KeepRound(Index, Count, bAfter);
			if (bAfter)
			{
				Put(Node, Count + TEXT(" = 0;"));
				First = Count + TEXT(" = ") + Each + TEXT("; ");
			}
			Put(Node, bBack ? FString::Printf(TEXT("for (int32 %s = (%s).Num() - 1; %s >= 0; %s--)"), *Each, *Is, *Each, *Each)
				: FString::Printf(TEXT("for (int32 %s = 0; %s < (%s).Num(); %s++)"), *Each, *Each, *Is, *Each));
			First += Item->LinkedTo.Num() ? FString::Printf(TEXT("const %s %s = %s[%s];"), *TypeName(Item->PinType), *One, *Is, *Each) : FString();
		}
	}
	else
	{
		Fail(Node, TEXT("Its macro isn't there any more. Delete this node, or choose another macro."));
		return nullptr;
	}
	RunBody(Node, Body, First);
	return Follow(FindOut(Node, TEXT("Completed")));
}

// What a node of a shape says of its size, as the call has it after where it is
FString FPurrGraphWriter::Sized(const UK2Node_CallFunction* Node)
{
	FString Out;
	for (const TCHAR* Size : { TEXT("Radius"), TEXT("HalfHeight"), TEXT("Extent"), TEXT("HalfSize"), TEXT("Orientation") })
	{
		Out += Node->FindPin(FName(Size)) ? TEXT(", ") + In(Node, Size) : FString();
	}
	return Out;
}

// What a trace or an overlap asks: the match as it is, or the past wired to it
FString FPurrGraphWriter::Asked(const UK2Node_CallFunction* Node)
{
	const UEdGraphPin* Rewound = Node->FindPinChecked(TEXT("Past"));
	return Past(Rewound) ? In(Rewound) + TEXT(".") : FString(TEXT("Match::"));
}

// The channel chosen on a node, false after an error
bool FPurrGraphWriter::Chosen(const UEdGraphPin* Channel, FString& Out)
{
	if (Channel->LinkedTo.Num())
	{
		Fail(Channel->GetOwningNode(), TEXT("Choose the Channel on the node: the match's build reads it."));
		return false;
	}
	Out = Channel->DefaultValue.IsEmpty() ? FString(TEXT("ECC_Visibility")) : Channel->DefaultValue;
	return true;
}

// What asks the player's screen, or for the past: its outputs are the call's own
void FPurrGraphWriter::RunAsked(const UK2Node_CallFunction* Node, const TCHAR* Form)
{
	FString Call = Form;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		const FString Hole = TEXT("{") + Pin->PinName.ToString() + TEXT("}");
		if (IsExec(Pin) || Pin->ParentPin || !Call.Contains(Hole))
		{
			continue;
		}
		FString With;
		if (Pin->PinName != TEXT("Channel"))
		{
			With = Pin->Direction == EGPD_Output ? Keep(Pin) : In(Pin);
		}
		else if (!Chosen(Pin, With))
		{
			return;
		}
		Call.ReplaceInline(*Hole, *With);
	}
	const UEdGraphPin* Return = Node->FindPin(S::PN_ReturnValue, EGPD_Output);
	Put(Node, (Return ? Keep(Return) + TEXT(" = ") : FString()) + Call + TEXT(";"));
}

// Who a trace or an overlap passes by: what's wired to Ignore, or this Actor, and each of Actors To Ignore
FString FPurrGraphWriter::PassedBy(const UK2Node_CallFunction* Node)
{
	const UEdGraphPin* Ignore = Node->FindPinChecked(TEXT("Ignore"));
	const UEdGraphPin* Others = Node->FindPinChecked(TEXT("ActorsToIgnore"));
	const FString One = Past(Ignore) ? In(Ignore) : FString(Me);
	if (!Past(Others))
	{
		return One;
	}
	const FString Each = In(Others), All = FString::Printf(TEXT("Ignored%d"), ++Made);
	Put(Node, TEXT("TArray<ASimulatedActor*> ") + All + TEXT(" = {") + One + TEXT("};"));
	Put(Node, All + TEXT(".Append(") + Each + TEXT(");"));
	return All;
}

// Match Line Trace By Channel, Match Multi Box Trace For Objects and the rest: the call of the same name, which the match's
// build reads the channel or the kinds of object of
void FPurrGraphWriter::RunTrace(const UK2Node_CallFunction* Node)
{
	const UEdGraphPin* Hit = Node->FindPin(TEXT("Hits"), EGPD_Output);
	const UEdGraphPin* Channel = Node->FindPin(TEXT("Channel"));
	const UEdGraphPin* Kinds = Node->FindPin(TEXT("ObjectTypes"));
	FString Objects, Which;
	if (Channel && !Chosen(Channel, Which))
	{
		return;
	}
	if (Kinds)
	{
		const UEdGraphPin* From = Past(Kinds);
		const UK2Node_MakeArray* Array = From ? Cast<UK2Node_MakeArray>(From->GetOwningNode()) : nullptr;
		for (const UEdGraphPin* One : Array ? Array->Pins : TArray<UEdGraphPin*>())
		{
			const int64 Value = One->Direction != EGPD_Input || One->LinkedTo.Num() ? INDEX_NONE : StaticEnum<EObjectTypeQuery>()->GetValueByNameString(One->DefaultValue);
			const ECollisionChannel Is = Value == INDEX_NONE ? ECC_MAX : UEngineTypes::ConvertToCollisionChannel(EObjectTypeQuery(Value));
			if (One->Direction == EGPD_Input && Is >= ECC_OverlapAll_Deprecated)
			{
				Objects.Empty();
				break;
			}
			Objects += One->Direction == EGPD_Input ? (Objects.IsEmpty() ? TEXT("") : TEXT(" | ")) + FString::Printf(TEXT("ECC_TO_BITFIELD(%s)"), *StaticEnum<ECollisionChannel>()->GetNameStringByValue(Is)) : FString();
		}
		if (Objects.IsEmpty())
		{
			Fail(Node, TEXT("Wire a Make Array to Object Types and choose the kinds of object on it, with no wires to them: the match's build reads them."));
			return;
		}
	}
	const FString By = PassedBy(Node);
	const FString Into = Keep(Hit ? Hit : Node->FindPinChecked(TEXT("Hit")));
	Put(Node, Keep(Given(Node)) + TEXT(" = ") + Asked(Node) + Node->FunctionReference.GetMemberName().ToString().RightChop(5) + TEXT("(") + Into + TEXT(", ") + In(Node, TEXT("Start")) + TEXT(", ") + In(Node, TEXT("End")) + Sized(Node)
		+ (Kinds ? TEXT(", ") + Objects : FString()) + TEXT(", ") + By + (Channel ? TEXT(", ") + Which : FString()) + TEXT(");"));
}

void FPurrGraphWriter::RunCall(const UK2Node_CallFunction* Node)
{
	const FName Name = Node->FunctionReference.GetMemberName();
	const UEdGraphPin* Gives = Given(Node);
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Function->GetOwnerClass() == UKismetArrayLibrary::StaticClass())
	{
		RunArray(Node);
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && IsMapOrSet(Function->GetOwnerClass()))
	{
		RunMapOrSet(Node);
		return;
	}
	if (Name == TEXT("PrintString"))
	{
		Put(Node, TEXT("UE_LOG(LogTemp, Display, TEXT(\"%s\"), *(") + In(Node, TEXT("InString")) + TEXT("));"));
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Function->GetOwnerClass() == UPurrMatchNodes::StaticClass() && (Function->FindPropertyByName(TEXT("Hit")) || Function->FindPropertyByName(TEXT("Hits"))))
	{
		RunTrace(Node);
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Purr::AskedForm(Name) && (Function->GetOwnerClass() == UPurrInputNodes::StaticClass() || Function->GetOwnerClass() == UPurrMatchNodes::StaticClass()))
	{
		RunAsked(Node, Purr::AskedForm(Name));
		return;
	}
	if (Name == TEXT("MatchSphereOverlapActors") || Name == TEXT("MatchBoxOverlapActors") || Name == TEXT("MatchCapsuleOverlapActors"))
	{
		const UEdGraphPin* Class = Node->FindPinChecked(TEXT("Class"));
		if (Class->LinkedTo.Num() || !Class->DefaultObject)
		{
			Fail(Node, TEXT("Choose the Class to look for on the node, with no wire to it: the match's build reads it."));
			return;
		}
		const FString By = PassedBy(Node);
		const FString Found = Keep(Node->FindPinChecked(TEXT("Found")));
		Put(Node, Keep(Gives) + TEXT(" = ") + Asked(Node) + Name.ToString().RightChop(5) + TEXT("(") + Found + TEXT(", ") + In(Node, TEXT("Location")) + Sized(Node) + TEXT(", ") + By + TEXT(");"));
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Function->GetOwnerClass() == UGameplayStatics::StaticClass()
		&& (Name == TEXT("OpenLevel") || Name == TEXT("OpenLevelBySoftObjectPtr")))
	{
		RunOpenLevel(Node, Name == TEXT("OpenLevelBySoftObjectPtr"));
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Function->GetOwnerClass() == UGameplayStatics::StaticClass()
		&& (Name == TEXT("GetActorOfClass") || Name == TEXT("GetAllActorsWithInterface") || Name == TEXT("GetAllActorsOfClass") || Name == TEXT("GetAllActorsWithTag") || Name == TEXT("GetAllActorsOfClassWithTag")))
	{
		RunFind(Node);
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Function->GetOwnerClass() == UGameplayStatics::StaticClass() && Name == TEXT("GetCurrentLevelName"))
	{
		// Nothing where what it gives is read only by Open Level nodes, through String to Name, each of which names the level
		// it's in again by it (RunOpenLevel)
		auto OnlyOpens = [](const UEdGraphPin* Pin, auto& Self) -> bool
		{
			for (const UEdGraphPin* To : Pin ? Pin->LinkedTo : TArray<UEdGraphPin*>())
			{
				const UK2Node_CallFunction* By = Cast<UK2Node_CallFunction>(To->GetOwningNode());
				const FName Its = By ? By->FunctionReference.GetMemberName() : FName();
				if (Its == TEXT("Conv_StringToName") ? !Self(By->GetReturnValuePin(), Self) : Its != TEXT("OpenLevel"))
				{
					return false;
				}
			}
			return true;
		};
		if (!OnlyOpens(Node->GetReturnValuePin(), OnlyOpens))
		{
			Put(Node, Keep(Node->GetReturnValuePin()) + TEXT(" = UGameplayStatics::GetCurrentLevelName(") + Me + TEXT(");"));
		}
		else
		{
			Because(Node, TEXT("The level it's in, which each Open Level that takes it asks for itself"));
		}
		return;
	}
	if (IsTimer(Node->GetTargetFunction()))
	{
		RunTimer(Node);
		return;
	}
	const FString Does = Call(Node);
	if (Does.IsEmpty())
	{
		return; // A Message, which wrote its own lines
	}
	Put(Node, (Gives && Gives->LinkedTo.Num() ? Keep(Gives) + TEXT(" = ") : FString()) + Does + TEXT(";"));
}

// Those the match has, as simulated C++ finds them (compiler/unreal/finds.inc)
void FPurrGraphWriter::RunFind(const UK2Node_CallFunction* Node)
{
	FString Takes = Me;
	if (const UEdGraphPin* Class = Node->FindPin(TEXT("ActorClass")))
	{
		const UClass* Of = Class->LinkedTo.Num() ? nullptr : Cast<UClass>(Class->DefaultObject);
		const bool bAny = Of == AActor::StaticClass();
		if (!Of || (!bAny && !Of->IsChildOf(ASimulatedActor::StaticClass())))
		{
			Fail(Node, TEXT("Choose a simulated Actor's class in 'Actor Class' on the node, with no wire to it: the match keeps a list of each class it looks for, and has no other Actors."));
			return;
		}
		Takes += TEXT(", ") + (bAny ? FString(TEXT("AActor")) : NameOf(Of)) + TEXT("::StaticClass()");
	}
	if (const UEdGraphPin* Face = Node->FindPin(TEXT("Interface")))
	{
		const UClass* Of = Face->LinkedTo.Num() ? nullptr : Cast<UClass>(Face->DefaultObject);
		if (!IsFace(Of))
		{
			Fail(Node, TEXT("Choose one of the project's interfaces in 'Interface' on the node, with no wire to it: the match's build reads it."));
			return;
		}
		Takes += TEXT(", ") + NameOfFace(Of, TEXT("U")) + TEXT("::StaticClass()");
	}
	if (Node->FindPin(TEXT("Tag")))
	{
		Takes += TEXT(", ") + In(Node, TEXT("Tag"));
	}
	const UEdGraphPin* All = Node->FindPin(TEXT("OutActors"), EGPD_Output), *Gives = Given(Node);
	const FString Does = TEXT("UGameplayStatics::") + Node->FunctionReference.GetMemberName().ToString() + TEXT("(") + Takes;
	if (All && All->LinkedTo.Num())
	{
		Put(Node, Does + TEXT(", ") + Keep(All) + TEXT(");"));
	}
	else if (!All && Gives && Gives->LinkedTo.Num())
	{
		Put(Node, Keep(Gives) + TEXT(" = ") + Does + TEXT(");"));
	}
	else
	{
		Because(Node, TEXT("Nothing takes what it finds"));
	}
}

// Open Level (by Name), and by Object Reference: the match's, at the end of the tick and on every machine, as simulated C++'s
// UGameplayStatics::OpenLevel is. The build reads which level: one typed on the node, one
// chosen in its Level, or Get Current Level Name wired to it for the one it's in, again
void FPurrGraphWriter::RunOpenLevel(const UK2Node_CallFunction* Node, bool bSoft)
{
	const UEdGraphPin* Level = Node->FindPin(bSoft ? TEXT("Level") : TEXT("LevelName"));
	if (!Level)
	{
		Fail(Node, TEXT("This Open Level node has no level to open: replace it with a new one."));
		return;
	}
	if (!bSoft && Level->LinkedTo.Num() == 1)
	{
		// Get Current Level Name, through the String to Name conversion the editor puts between them
		const UEdGraphNode* From = Level->LinkedTo[0]->GetOwningNode();
		const UK2Node_CallFunction* Conv = Cast<UK2Node_CallFunction>(From);
		if (Conv && Conv->FunctionReference.GetMemberName() == TEXT("Conv_StringToName"))
		{
			const UEdGraphPin* Text = Conv->FindPin(TEXT("InString"));
			From = Text && Text->LinkedTo.Num() == 1 ? Text->LinkedTo[0]->GetOwningNode() : nullptr;
		}
		const UK2Node_CallFunction* Here = Cast<UK2Node_CallFunction>(From);
		if (Here && Here->FunctionReference.GetMemberName() == TEXT("GetCurrentLevelName"))
		{
			Put(Node, FString::Printf(TEXT("UGameplayStatics::OpenLevel(%s, FName(*UGameplayStatics::GetCurrentLevelName(%s)));"), Me, Me));
			return;
		}
	}
	const FString Named = LevelOn(Level, bSoft);
	if (Named.IsEmpty())
	{
		Fail(Node, bSoft ? TEXT("Choose the level in Level, with no wire to it: the match's build reads which levels it opens.")
			: TEXT("Type the level's name in Level Name, or wire Get Current Level Name to it for this level again: the match's build reads which levels it opens."));
		return;
	}
	Put(Node, FString::Printf(TEXT("UGameplayStatics::OpenLevel(%s, TEXT(\"%s\"));"), Me, *Named));
}

// The level typed or chosen on a node's pin, as text in the C++: empty with none, or with a wire to it
FString FPurrGraphWriter::LevelOn(const UEdGraphPin* Level, bool bSoft)
{
	if (!Level || Level->LinkedTo.Num())
	{
		return FString();
	}
	const FString Named = bSoft ? FSoftObjectPath(Level->DefaultValue).GetLongPackageName() : Level->DefaultValue;
	return Named == TEXT("None") ? FString() : Named.ReplaceCharWithEscapedChar();
}

// Load and Unload Stream Level, by Name and by Object Reference: simulated C++'s. The match
// has done it at the end of the tick, so what's wired to one, its Completed, goes on in the next, as after a Delay
void FPurrGraphWriter::RunStream(const UK2Node_CallFunction* Node)
{
	const FString Name = Node->FunctionReference.GetMemberName().ToString();
	const bool bSoft = Name.EndsWith(TEXT("BySoftObjectPtr"));
	const FString Named = LevelOn(Node->FindPin(bSoft ? TEXT("Level") : TEXT("LevelName")), bSoft);
	if (Named.IsEmpty())
	{
		Fail(Node, bSoft ? TEXT("Choose the level in Level, with no wire to it: the match's build reads which levels it streams.")
			: TEXT("Type the level's name in Level Name, with no wire to it: the match's build reads which levels it streams."));
		return;
	}
	const bool bUnload = Name.StartsWith(TEXT("Unload"));
	Put(Node, FString(bUnload ? TEXT("UGameplayStatics::UnloadStreamLevel") : TEXT("UGameplayStatics::LoadStreamLevel")) + TEXT("(") + Me + TEXT(", TEXT(\"") + Named
		+ (bUnload ? TEXT("\"), FLatentActionInfo(), false);") : TEXT("\"), true, false, FLatentActionInfo());")));
	if (Next(Node->FindPin(S::PN_Then, EGPD_Output)))
	{
		RunDelay(Node);
	}
}

void FPurrGraphWriter::Run(const UEdGraphPin* Exec, const FStops& Stops)
{
	const int32 Had = Running.Num();
	const UEdGraphPin* To = Follow(Exec);
	while (To && !Stops.Contains(To) && !bTangled)
	{
		const UEdGraphNode* Node = To->GetOwningNode();
		TArray<const UEdGraphPin*> Came;
		Coming.RemoveAndCopyValue(To, Came);
		Followed.Append(Came);
		if (IsBreak(To))
		{
			if (const FString* Stop = Breaks.Find(Node))
			{
				Put(Node, *Stop + TEXT(" = true;"));
			}
			else
			{
				Fail(Node, TEXT("Its Break is for its own Loop Body to come to. From elsewhere, or after a Delay, the loop is already over."));
			}
			break;
		}
		if (Running.Contains(Node))
		{
			Fail(Node, TEXT("The graph goes back to this node. Go round with For Loop, For Each Loop or While Loop."));
			break;
		}
		Running.Add(Node);
		Ran.Add(Node);
		Owner.Ran.Add(Node);
		Told.Remove(Node);
		ON_SCOPE_EXIT
		{
			if (!Told.Contains(Node))
			{
				Lost(Node);
			}
		};
		TOptional<const UEdGraphPin*> After; // What comes next, of a node with other ways on than Then
		if (!Node->IsNodeEnabled())
		{
			Fail(Node, TEXT("It's disabled. Enable it, or wire past it."));
		}
		else if (const UK2Node_VariableSet* Sets = Cast<UK2Node_VariableSet>(Node))
		{
			const FString Set = Variable(Node);
			Put(Node, Set + TEXT(" = ") + In(Node, Sets->GetVarName()) + TEXT(";"));
		}
		else if (const UK2Node_VariableSetRef* SetsBy = Cast<UK2Node_VariableSetRef>(Node))
		{
			const FString Set = Place(SetsBy->GetTargetPin());
			Put(Node, Set + TEXT(" = ") + In(SetsBy->GetValuePin()) + TEXT(";"));
		}
		else if (const UK2Node_AssignmentStatement* Assigns = Cast<UK2Node_AssignmentStatement>(Node)) // A macro's own variable's
		{
			const FString Set = In(Assigns->GetVariablePin());
			Put(Node, Set + TEXT(" = ") + In(Assigns->GetValuePin()) + TEXT(";"));
		}
		else if (Cast<UK2Node_SetFieldsInStruct>(Node))
		{
			const UEdGraphPin* Of = Node->FindPinChecked(TEXT("StructRef"));
			const FString Set = Place(Of);
			bool bAny = false;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == EGPD_Input && !IsExec(Pin) && !Pin->ParentPin && Pin != Of)
				{
					bAny = true;
					Put(Node, Set + TEXT(".") + Member(Node, CastChecked<UK2Node_SetFieldsInStruct>(Node)->StructType, Pin->PinName.ToString()) + TEXT(" = ") + In(Pin) + TEXT(";"));
				}
			}
			if (!bAny)
			{
				Because(Node, TEXT("No member of the struct is chosen on it"));
			}
		}
		else if (const UK2Node_MatchResult* Ends = Cast<UK2Node_MatchResult>(Node))
		{
			const FString Set = Result(Ends);
			if (Ends->FindPin(UK2Node_MatchResult::PN_Result))
			{
				Put(Node, Set + TEXT(" = ") + In(Node, UK2Node_MatchResult::PN_Result) + TEXT(";"));
			}
		}
		else if (const UK2Node_Timeline* Plays = Cast<UK2Node_Timeline>(Node))
		{
			RunTimeline(Plays, To);
			break;
		}
		else if (IsDelay(Node))
		{
			const UK2Node_CallFunction* Waits = CastChecked<UK2Node_CallFunction>(Node);
			IsStream(Node) ? RunStream(Waits) : RunDelay(Waits);
			break;
		}
		else if (const UK2Node_CallFunction* Calls = Cast<UK2Node_CallFunction>(Node))
		{
			const UFunction* Function = Calls->GetTargetFunction();
			if (Function && (Function->HasMetaData(TEXT("ExpandEnumAsExecs")) || Function->HasMetaData(TEXT("ExpandBoolAsExecs"))))
			{
				Fail(Node, TEXT("The match can't follow the white pins of ExpandEnumAsExecs or ExpandBoolAsExecs. Take that off the function, and use a Switch or a Branch."));
				break;
			}
			RunCall(Calls);
		}
		else if (const UK2Node_IfThenElse* Branch = Cast<UK2Node_IfThenElse>(Node))
		{
			After = RunChoice(Node, In(Node, S::PN_Condition), Branch->GetThenPin(), Branch->GetElsePin(), Stops);
		}
		else if (const UK2Node_DynamicCast* Casts = Cast<UK2Node_DynamicCast>(Node))
		{
			if (!CanCast(Casts->TargetType))
			{
				Fail(Node, NoCast);
				break;
			}
			const FString Is = Keep(Casts->GetCastResultPin());
			Put(Node, Is + TEXT(" = ") + this->Casts(Casts) + TEXT(";"));
			After = RunChoice(Node, Is, Node->FindPin(S::PN_Then), Node->FindPin(S::PN_CastFailed), Stops);
		}
		else if (const UK2Node_GetDataTableRow* Finds = Cast<UK2Node_GetDataTableRow>(Node))
		{
			After = RunRow(Finds, Stops);
		}
		else if (const UK2Node_MultiGate* Gate = Cast<UK2Node_MultiGate>(Node))
		{
			After = RunGate(Gate, To, Stops);
		}
		else if (Cast<UK2Node_ExecutionSequence>(Node))
		{
			TArray<const UEdGraphPin*> Each;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == EGPD_Output && Next(Pin))
				{
					Each.Add(Pin);
				}
			}
			Told.Add(Node); // What's wired to it in their order, which it is
			for (int32 i = 0; i + 1 < Each.Num(); i++)
			{
				Run(Each[i], {});
			}
			After = Each.Num() ? Follow(Each.Last()) : nullptr;
		}
		else if (Cast<UK2Node_SwitchEnum>(Node) || Cast<UK2Node_SwitchInteger>(Node) || Cast<UK2Node_SwitchString>(Node) || Cast<UK2Node_SwitchName>(Node))
		{
			TArray<const UEdGraphPin*> Arms = Ways(Node);
			const UEdGraphPin* Is = Node->FindPin(TEXT("Selection"));
			const UEdGraphPin* Rest = CastChecked<UK2Node_Switch>(Node)->GetDefaultPin();
			const UEdGraphPin* Meet = Arms.Num() ? Join(Arms) : nullptr;
			FStops Until = Stops;
			if (Meet)
			{
				Until.Add(Meet);
			}
			const UK2Node_SwitchString* Texts = Cast<UK2Node_SwitchString>(Node);
			const FString Type = TypeName(Is->PinType);
			FString Of = In(Is);
			if (Of.Contains(TEXT("("))) // Worked out once, as Blueprint does
			{
				const FString Once = Keep(Is);
				Put(Node, Once + TEXT(" = ") + Of + TEXT(";"));
				Of = Once;
			}
			auto Runs = [&Until](const UEdGraphPin* Arm) { return Arm && Next(Arm) && !Until.Contains(Next(Arm)); };
			const TCHAR* Else = TEXT("");
			for (const UEdGraphPin* Arm : Arms)
			{
				if (Arm != Rest && (Runs(Arm) || Runs(Rest)))
				{
					const FString Name = Arm->PinName.ToString();
					Put(Node, Else + (Texts ? FString::Printf(TEXT("if ((%s).Equals(%s, ESearchCase::%s))"), *Of, *Purr::Quoted(Name), Texts->bIsCaseSensitive ? TEXT("CaseSensitive") : TEXT("IgnoreCase"))
						: FString::Printf(TEXT("if (%s == %s)"), *Of, Cast<UK2Node_SwitchEnum>(Node) ? *Entry(Type, Name) : Cast<UK2Node_SwitchName>(Node) ? *Purr::Quoted(Name) : *Name)));
					RunBlock(Node, Runs(Arm) ? Arm : nullptr, Until);
					Else = TEXT("else ");
				}
			}
			if (Runs(Rest))
			{
				if (*Else)
				{
					Put(Node, TEXT("else"));
				}
				RunBlock(Node, Rest, Until);
			}
			else if (!*Else)
			{
				Because(Node, TEXT("Every way on from it comes to the same, or to nothing"));
			}
			for (const UEdGraphPin* Arm : Arms)
			{
				if (!Runs(Arm))
				{
					Follow(Arm);
				}
			}
			After = Meet;
		}
		else if (Cast<UK2Node_FunctionResult>(Node))
		{
			TArray<const UEdGraphPin*> Gives;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction == EGPD_Input && !IsExec(Pin) && !Pin->ParentPin) Gives.Add(Pin);
			}
			if (bApart && Gives.Num())
			{
				Fail(Node, TEXT("A state's pin runs in a method of its own, which gives nothing back: set a variable, and return it after the State Machine node."));
				break;
			}
			// C++'s own function returns what it says it does, and a Blueprint's its one output
			const bool bNative = Overrides && Overrides->HasAnyFunctionFlags(FUNC_Native);
			const UEdGraphPin* Returned = nullptr;
			for (const UEdGraphPin* Pin : Gives)
			{
				if (bNative ? Pin->PinName == S::PN_ReturnValue : Gives.Num() == 1)
				{
					Returned = Pin;
					continue;
				}
				Put(Node, Purr::CodeName(Pin->PinName.ToString()) + TEXT(" = ") + In(Pin) + TEXT(";")); // A reference the caller gave
			}
			Put(Node, Returned ? TEXT("return ") + In(Returned) + TEXT(";") : FString(TEXT("return;")));
			break;
		}
		else if (Cast<UK2Node_MacroInstance>(Node))
		{
			After = RunMacro(Node, Stops);
		}
		else if (Cast<UK2Node_MapForEach>(Node) || Cast<UK2Node_SetForEach>(Node))
		{
			After = RunEach(Node);
		}
		else if (const UK2Node_ForEachElementInEnum* Entries = Cast<UK2Node_ForEachElementInEnum>(Node))
		{
			After = RunEntries(Entries);
		}
		else if (Cast<UK2Node_MatchCommand>(Node))
		{
			Fail(Node, TEXT("It makes the Custom Event it's wired to a command, so it goes right after one, with nothing between."));
			break;
		}
		else if (Cast<UK2Node_MatchViewCall>(Node))
		{
			Fail(Node, TEXT("It makes the Custom Event it's wired to a view call, so it goes right after one, with nothing between. Here, call that event."));
			break;
		}
		else if (Cast<UK2Node_CopyMatchField>(Node))
		{
			Fail(Node, TEXT("It copies what this machine shows, for a graph that isn't simulated, such as Event Tick's. Here, use Match Find All and a For Each Loop."));
			break;
		}
		else if (const UK2Node_StateMachine* Machine = Cast<UK2Node_StateMachine>(Node))
		{
			RunMachine(Machine);
		}
		else
		{
			CantUse(Node);
		}
		To = After.IsSet() ? After.GetValue() : Follow(Node->FindPin(S::PN_Then, EGPD_Output));
	}
	Running.SetNum(Had);
}

// What an entry's graph is, or what an event overrides. Null for an event of its own, which is given copies
static const UFunction* Declares(const UEdGraphNode* Node)
{
	if (const UK2Node_Event* Event = Cast<UK2Node_Event>(Node))
	{
		return Event->bOverrideFunction ? Event->FindEventSignatureFunction() : nullptr;
	}
	const UClass* Of = Node->IsA<UK2Node_FunctionEntry>() ? FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node)->GeneratedClass.Get() : nullptr;
	return Of ? Of->FindFunctionByName(Node->GetGraph()->GetFName()) : nullptr;
}

FString FPurrGraphWriter::Params(const UEdGraphNode* Node)
{
	TArray<FString> All;
	const UFunction* Its = Declares(Node);
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction != EGPD_Output || IsExec(Pin) || Pin->ParentPin || Pin->PinType.PinCategory == S::PC_Delegate || Pin->PinName == WorldContext)
		{
			continue;
		}
		const FString Type = TypeName(Pin->PinType);
		if (Type.IsEmpty())
		{
			Fail(Node, FString::Printf(TEXT("The match can't take '%s', %s."), *Pin->GetDisplayName().ToString(), *S::TypeToText(Pin->PinType).ToString()));
			continue;
		}
		if (Its && ByReference(Its, Pin->PinName))
		{
			All.Add(Type + TEXT("& ") + Purr::CodeName(Pin->PinName.ToString()));
			continue;
		}
		const bool bWhole = Pin->PinType.IsContainer() || Type == TEXT("FString") || (Cast<UK2Node_MatchEvent>(Node) && Type != TEXT("FPlayerID"));
		All.Add((bWhole ? TEXT("const ") + Type + TEXT("&") : Type) + TEXT(" ") + Purr::CodeName(Pin->PinName.ToString()));
	}
	return FString::Join(All, TEXT(", "));
}

TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::Whole(const UEdGraphNode* From, const FString& Head, const TArray<FString>& More, const FString& Tail)
{
	for (const UEdGraphPin* Pin : From->Pins)
	{
		if (Pin->Direction == EGPD_Output && !IsExec(Pin))
		{
			Methods[0].Own.Add(Purr::CodeName(Pin->PinName.ToString()));
		}
	}
	for (const FString& One : More) // `int32& Half`: its name
	{
		FString Name;
		One.Split(TEXT(" "), nullptr, &Name, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		Methods[0].Own.Add(Name);
	}
	const UFunction* Overridden = From->IsA<UK2Node_Event>() ? Declares(From) : nullptr;
	for (const UEdGraphPin* Pin : From->Pins) // An event has a copy, whatever its function takes, as an event graph goes on after its caller
	{
		if (Overridden && Pin->Direction == EGPD_Output && !IsExec(Pin) && !Pin->ParentPin && !TypeName(Pin->PinType).IsEmpty() && ByReference(Overridden, Pin->PinName))
		{
			const FString Name = Purr::CodeName(Pin->PinName.ToString()), Its = Name + TEXT("_Its");
			Locals.Add(FString::Printf(TEXT("%s %s = %s;"), *TypeName(Pin->PinType), *Its, *Name));
			Kept.Add(Pin, Its);
			Methods[0].Own.Add(Its);
		}
	}
	Begin(From);
	if (const UK2Node_MatchCommand* Asks = Cast<UK2Node_MatchCommand>(From))
	{
		Begin(Asks->GetCommand());
	}
	Root = From->FindPin(S::PN_Then, EGPD_Output);
	Run(Root, {});
	Missed(Root);
	if (!Unreached.IsEmpty() && !(Lines.Num() && Lines.Last().Text.TrimStart().StartsWith(TEXT("return ")))) // A path that comes to no Return Node gives this, as in Unreal
	{
		Put(From, TEXT("return ") + Unreached + TEXT(";"));
	}
	const TArray<FLine> After = Finish();
	TArray<FString> Takes = More;
	if (const FString Given = Params(From); !Given.IsEmpty())
	{
		Takes.Insert(Given, 0);
	}
	TArray<FLine> All;
	All.Add({ Head + TEXT("(") + FString::Join(Takes, TEXT(", ")) + TEXT(")") + Tail, From });
	All.Add({ TEXT("{"), From });
	for (const FString& Local : Locals)
	{
		All.Add({ TEXT("	") + Local, From });
	}
	All.Append(Lines);
	All.Add({ TEXT("}"), From });
	All.Append(After);
	return All;
}

TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::Event(const UEdGraphNode* Node, const FString& Head, const FString& Tail)
{
	return Whole(Node, Head, {}, Tail);
}

TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::Heard(const UK2Node_MatchEvent* Node, const FString& Head)
{
	return { { Head + TEXT("(") + Params(Node) + TEXT(");"), Node } };
}

TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::Shown(const UK2Node_MatchViewCall* Node)
{
	const UK2Node_Event* Event = Node->GetViewCall();
	const FString Name = Purr::CodeName(Event->GetFunctionName().ToString());
	const bool bFace = !Event->IsA<UK2Node_CustomEvent>(); // An interface's
	return { { FString::Printf(TEXT("VIEW_CALL(%s) UFUNCTION() %svoid %s(%s)%s;"), Node->bVerified ? TEXT("Verified") : TEXT(""), bFace ? TEXT("virtual ") : TEXT(""),
		*(bFace ? Name + TEXT("_Implementation") : Name), *Params(Event), bFace ? TEXT(" override") : TEXT("")), Event } };
}

TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::Command(const UK2Node_MatchCommand* Node)
{
	const UK2Node_CustomEvent* Event = Node->GetCommand();
	if (Node->bLocal)
	{
		// The Blueprint compiler keeps the actual event graph. Only its signature goes to the host.
		return { { FString::Printf(TEXT("COMMAND(Dev, Local) UFUNCTION() void %s(%s);"),
			*Purr::CodeName(Event->CustomFunctionName.ToString()), *Params(Event)), Event } };
	}
	Kept.Add(Node->FindPin(UK2Node_MatchCommand::PN_Sender), TEXT("CommandSender"));
	Methods[0].Own.Add(TEXT("CommandSender"));
	for (const UEdGraphPin* Pin : Event->Pins)
	{
		Methods[0].Own.Add(Purr::CodeName(Pin->PinName.ToString()));
	}
	TArray<FLine> All = Whole(Node, FString());
	const FString Given = Params(Event);
	All[0] = { FString::Printf(TEXT("COMMAND(WithSender%s%s%s) void %s(FPlayerID CommandSender%s)"), Node->bWithOwnership ? TEXT(", WithOwnership") : TEXT(""),
		Node->bSecret ? TEXT(", Secret") : TEXT(""), Node->bDev ? TEXT(", Dev") : TEXT(""),
		*Purr::CodeName(Event->CustomFunctionName.ToString()), *(Given.IsEmpty() ? Given : TEXT(", ") + Given)), Event };
	return All;
}

TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::Function(const UEdGraph* Graph, const UFunction* Over)
{
	TArray<UK2Node_FunctionEntry*> Entries;
	TArray<UK2Node_FunctionResult*> Results;
	Graph->GetNodesOfClass(Entries);
	Graph->GetNodesOfClass(Results);
	const UK2Node_FunctionEntry* Entry = Entries[0];
	const bool bLibrary = FPurrBlueprints::IsLibrary(FBlueprintEditorUtils::FindBlueprintForGraphChecked(Graph)->GeneratedClass);
	if (bLibrary)
	{
		Me = TEXT("nullptr");
	}
	const UFunction* Its = Declares(Entry), *First = Its ? Declared(Its) : nullptr;
	for (const UEdGraphPin* Pin : Entry->Pins)
	{
		if (First && Pin->Direction == EGPD_Output && Pin->PinType.IsArray() && !Pin->PinType.bIsConst && !ByReference(First, Pin->PinName) && IsChanged(Pin))
		{
			const UObject* By = First->GetOwnerClass()->ClassGeneratedBy;
			const FString Where = By ? By->GetName() : First->GetOwnerClass()->GetName(), Name = Pin->GetDisplayName().ToString();
			Fail(Entry, FString::Printf(TEXT("It changes the array '%s' it's given, which the %s of %s doesn't say, so its caller's would stay as it was. %s To change a copy, set a local variable to it."), *Name, *First->GetName(), *Where,
				*(By ? FString::Printf(TEXT("In %s open %s, and tick Pass-by-Reference on '%s'."), *Where, *First->GetName(), *Name) : FString::Printf(TEXT("In C++ take it as UPARAM(ref) TArray<...>& %s."), *Name))));
		}
	}
	if (Over) // As C++ overrides it, which purr reads as the method itself (compiler/unreal/lex.c)
	{
		Overrides = Over;
		FString Gives, Why;
		TArray<FString> Takes;
		if (!Signature(Over, Gives, Takes, &Why, &Unreached))
		{
			Fail(Entry, Why);
		}
		AddLocals(Entry);
		TArray<FLine> All = Whole(Entry, FString(), Takes);
		All[0].Text = TEXT("virtual ") + Gives + TEXT(" ") + Purr::CodeName(Graph->GetName()) + TEXT("_Implementation(") + FString::Join(Takes, TEXT(", ")) + TEXT(")")
			+ (Over->HasAnyFunctionFlags(FUNC_Const) ? TEXT(" const override") : TEXT(" override"));
		return All;
	}
	FString Gives = TEXT("void");
	TArray<FString> Outputs; // With more than one, each is a reference the function sets
	if (Results.Num())
	{
		for (const UEdGraphPin* Pin : Results[0]->Pins)
		{
			if (Pin->Direction == EGPD_Input && !IsExec(Pin) && !Pin->ParentPin)
			{
				Gives = TypeName(Pin->PinType);
				if (Gives.IsEmpty())
				{
					Fail(Results[0], FString::Printf(TEXT("The match can't hold '%s', %s."), *Pin->GetDisplayName().ToString(), *S::TypeToText(Pin->PinType).ToString()));
				}
				Outputs.Add(Gives + TEXT("& ") + Purr::CodeName(Pin->PinName.ToString()));
				Unreached = Nothing(Pin->PinType);
			}
		}
	}
	if (Outputs.Num() > 1 || Gives.IsEmpty())
	{
		Gives = TEXT("void");
		Unreached.Reset();
	}
	else
	{
		Outputs.Reset();
	}
	AddLocals(Entry);
	return Whole(Entry, (bLibrary ? TEXT("static ") : TEXT("")) + Gives + TEXT(" ") + Purr::CodeName(Graph->GetName()), Outputs);
}

void FPurrGraphWriter::AddLocals(const UK2Node_FunctionEntry* Entry)
{
	for (const FBPVariableDescription& Local : Entry->LocalVariables)
	{
		const FString Type = TypeName(Local.VarType), Name = Local.VarName.ToString();
		if (Type.IsEmpty())
		{
			Fail(Entry, FString::Printf(TEXT("The match can't hold the local variable '%s', %s."), *Name, *S::TypeToText(Local.VarType).ToString()));
			continue;
		}
		Locals.Add(FString::Printf(TEXT("%s %s = %s;"), *Type, *Purr::CodeName(Name), *Literal(Entry, Local.VarType, Local.DefaultValue, nullptr, Name)));
	}
}
