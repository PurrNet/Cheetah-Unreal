// What runs of a simulated graph, as statements of simulated C++

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "K2Node_CallArrayFunction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MapForEach.h"
#include "K2Node_SetForEach.h"
#include "K2Node_MatchCommand.h"
#include "K2Node_MatchEvent.h"
#include "K2Node_StateMachine.h"
#include "K2Node_SwitchEnum.h"
#include "K2Node_VariableSet.h"
#include "Kismet/GameplayStatics.h"
#include "PurrNames.h"
#include "UObject/SoftObjectPath.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

namespace
{
	const UEdGraphPin* FindOut(const UEdGraphNode* Node, const TCHAR* Name)
	{
		return Node->FindPin(FName(Name), EGPD_Output);
	}

	FName MacroOf(const UEdGraphNode* Node)
	{
		const UK2Node_MacroInstance* Macro = Cast<UK2Node_MacroInstance>(Node);
		const UEdGraph* Graph = Macro ? Macro->GetMacroGraph() : nullptr;
		return Graph && Graph->GetOutermost()->GetName() == TEXT("/Engine/EditorBlueprintResources/StandardMacros") ? Graph->GetFName() : NAME_None;
	}
}

void FPurrGraphWriter::Put(const UEdGraphNode* Node, const FString& Text)
{
	if (Lines.Num() > 5000 && !bTangled)
	{
		bTangled = true;
		Fail(Node, TEXT("This graph's branches meet again in too many ways to be written out. Move what they share into a function."));
	}
	Lines.Add({ FString::ChrN(Depth, TEXT('\t')) + Text, Node });
}

FString FPurrGraphWriter::Fail(const UEdGraphNode* Node, const FString& Why)
{
	Owner.Fail(Node, Why);
	return TEXT("0");
}

FString FPurrGraphWriter::Keep(const UEdGraphPin* Pin)
{
	if (const FString* Had = Kept.Find(Pin))
	{
		return Use(*Had, Pin);
	}
	const FString Name = FString::Printf(TEXT("Kept%d"), ++Made);
	const FString Type = TypeName(Pin->PinType);
	if (Type.IsEmpty())
	{
		Fail(Pin->GetOwningNode(), FString::Printf(TEXT("The match can't hold what '%s' gives, %s."), *Pin->GetDisplayName().ToString(), *S::TypeToText(Pin->PinType).ToString()));
	}
	else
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
	TArray<const UEdGraphPin*> All;
	if (IsDelay(Node)) // What's after one isn't after what the rest comes to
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
	if (Cast<UK2Node_ExecutionSequence>(Node)) // One after another: how it ends is how its last does
	{
		while (All.Num() > 1 && !Next(All.Last()))
		{
			All.Pop();
		}
		return { All.Last() };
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
	return Meet;
}

const UEdGraphPin* FPurrGraphWriter::RunMacro(const UEdGraphNode* Node, const FStops& Stops)
{
	const FName Macro = MacroOf(Node);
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
	// What a loop reads each time round is an expression: a call run as a line ahead of it would run once
	const TCHAR* EachTime = TEXT("A pure function with more than one output can't be read each time round a loop. Set a variable to it before the loop and at the end of its body, and wire that.");
	if (Macro == TEXT("ForLoop") || Macro == TEXT("ForLoopWithBreak"))
	{
		const FString Low = In(Node, TEXT("FirstIndex"));
		const int32 Ahead = Lines.Num();
		const FString High = In(Node, TEXT("LastIndex"));
		if (Lines.Num() != Ahead)
		{
			Fail(Node, EachTime);
		}
		Put(Node, FString::Printf(TEXT("for (int32 %s = %s; %s <= %s; %s++)"), *Count, *Low, *Count, *High, *Count));
		Kept.Add(FindOut(Node, TEXT("Index")), Count);
		Methods[Current].Own.Add(Count);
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
	else if (Macro == TEXT("ForEachLoop") || Macro == TEXT("ForEachLoopWithBreak"))
	{
		const UEdGraphPin* Array = Node->FindPin(TEXT("Array"), EGPD_Input);
		const UEdGraphPin* Item = FindOut(Node, TEXT("Array Element"));
		const UEdGraphPin* Index = FindOut(Node, TEXT("Array Index"));
		const UEdGraphPin* From = Past(Array);
		const UK2Node_CallFunction* All = From ? Cast<UK2Node_CallFunction>(From->GetOwningNode()) : nullptr;
		Kept.Add(Item, One);
		Kept.Add(Index, Count);
		Methods[Current].Own.Append({ One, Count });
		if (All && All->FunctionReference.GetMemberName() == TEXT("MatchFindAll"))
		{
			const UEdGraphPin* Chosen = All->FindPin(TEXT("Class"));
			const UClass* Class = Past(Chosen) ? nullptr : Cast<UClass>(Chosen->DefaultObject);
			if (!Class || Index->LinkedTo.Num())
			{
				Fail(Class ? Node : All, Class ? TEXT("What Match Find All finds has no Array Index. Count in a variable.") : TEXT("Match Find All's Class is chosen on the node itself, with no wire to it."));
				return nullptr;
			}
			const FString Name = NameOf(Class);
			Put(Node, FString::Printf(TEXT("for (%s* %s : Match::FindAll<%s>())"), *Name, *One, *Name));
		}
		else
		{
			const FString Is = Looped(Array);
			Put(Node, FString::Printf(TEXT("for (int32 %s = 0; %s < (%s).Num(); %s++)"), *Count, *Count, *Is, *Count));
			First = Item->LinkedTo.Num() ? FString::Printf(TEXT("const %s %s = %s[%s];"), *TypeName(Item->PinType), *One, *Is, *Count) : FString();
		}
	}
	else
	{
		Fail(Node, TEXT("A simulated graph can't use this macro. It has For Loop and For Each Loop, with a Break and without, While Loop and Is Valid: what another remembers between ticks goes in a variable, and what it shares in a function."));
		return nullptr;
	}
	RunBody(Node, Body, First);
	return Next(FindOut(Node, TEXT("Completed")));
}

void FPurrGraphWriter::RunCall(const UK2Node_CallFunction* Node)
{
	const FName Name = Node->FunctionReference.GetMemberName();
	const UEdGraphPin* Gives = Given(Node);
	if (Cast<UK2Node_CallArrayFunction>(Node))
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
	if (Name == TEXT("MatchLineTrace") || Name == TEXT("MatchSphereTrace"))
	{
		const UEdGraphPin* Channel = Node->FindPinChecked(TEXT("Channel"));
		const UEdGraphPin* Ignore = Node->FindPinChecked(TEXT("Ignore"));
		const bool bBall = Name == TEXT("MatchSphereTrace");
		if (Channel->LinkedTo.Num())
		{
			Fail(Node, TEXT("Choose the Channel on the node: the match's build reads it."));
		}
		const FString Wide = bBall ? TEXT(", ") + In(Node, TEXT("Radius")) : FString();
		const FString By = Past(Ignore) ? In(Ignore) : FString(TEXT("this"));
		const FString Hit = Keep(Node->FindPinChecked(TEXT("Hit")));
		Put(Node, Keep(Gives) + TEXT(" = Match::") + (bBall ? TEXT("SphereTrace(") : TEXT("LineTrace(")) + Hit + TEXT(", ") + In(Node, TEXT("Start")) + TEXT(", ") + In(Node, TEXT("End")) + Wide
			+ TEXT(", ") + By + TEXT(", ") + (Channel->DefaultValue.IsEmpty() ? FString(TEXT("ECC_Visibility")) : Channel->DefaultValue) + TEXT(");"));
		return;
	}
	if (Name == TEXT("MatchSphereOverlapActors") || Name == TEXT("MatchBoxOverlapActors"))
	{
		const UEdGraphPin* Class = Node->FindPinChecked(TEXT("Class"));
		const UEdGraphPin* Ignore = Node->FindPinChecked(TEXT("Ignore"));
		const bool bBall = Name == TEXT("MatchSphereOverlapActors");
		if (Class->LinkedTo.Num() || !Class->DefaultObject)
		{
			Fail(Node, TEXT("Choose the Class to look for on the node, with no wire to it: the match's build reads it."));
			return;
		}
		const FString By = Past(Ignore) ? In(Ignore) : FString(TEXT("this"));
		const FString Found = Keep(Node->FindPinChecked(TEXT("Found")));
		Put(Node, Keep(Gives) + TEXT(" = Match::") + (bBall ? TEXT("SphereOverlapActors(") : TEXT("BoxOverlapActors(")) + Found + TEXT(", ") + In(Node, TEXT("Location")) + TEXT(", ")
			+ In(Node, bBall ? TEXT("Radius") : TEXT("Extent")) + TEXT(", ") + By + TEXT(");"));
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Function->GetOwnerClass() == UGameplayStatics::StaticClass()
		&& (Name == TEXT("OpenLevel") || Name == TEXT("OpenLevelBySoftObjectPtr")))
	{
		RunOpenLevel(Node, Name == TEXT("OpenLevelBySoftObjectPtr"));
		return;
	}
	if (const UFunction* Function = Node->GetTargetFunction(); Function && Function->GetOwnerClass() == UGameplayStatics::StaticClass() && Name == TEXT("GetCurrentLevelName"))
	{
		// Run in its place: what it gives is read only by Open Level nodes, through String to Name, each of which names the
		// level it's in again by it (RunOpenLevel)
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
			Fail(Node, TEXT("The match knows the level it's in only to open it again: wire this to Open Level's Level Name."));
		}
		return;
	}
	const FString Does = Call(Node);
	Put(Node, (Gives && Gives->LinkedTo.Num() ? Keep(Gives) + TEXT(" = ") : FString()) + Does + TEXT(";"));
}

// Open Level (by Name), and by Object Reference: the match's, at the end of the tick and on every machine, as simulated C++'s
// UGameplayStatics::OpenLevel is (notes/unreal/scene-loads.md). The build reads which level: one typed on the node, one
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
			Put(Node, TEXT("UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)));"));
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
	Put(Node, FString::Printf(TEXT("UGameplayStatics::OpenLevel(this, TEXT(\"%s\"));"), *Named));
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

// Load and Unload Stream Level, by Name and by Object Reference: simulated C++'s (notes/unreal/scene-loads.md). The match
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
	Put(Node, FString(bUnload ? TEXT("UGameplayStatics::UnloadStreamLevel") : TEXT("UGameplayStatics::LoadStreamLevel")) + TEXT("(this, TEXT(\"") + Named
		+ (bUnload ? TEXT("\"), FLatentActionInfo(), false);") : TEXT("\"), true, false, FLatentActionInfo());")));
	if (Next(Node->FindPin(S::PN_Then, EGPD_Output)))
	{
		RunDelay(Node);
	}
}

void FPurrGraphWriter::Run(const UEdGraphPin* Exec, const FStops& Stops)
{
	const int32 Had = Running.Num();
	const UEdGraphPin* To = Next(Exec);
	while (To && !Stops.Contains(To) && !bTangled)
	{
		const UEdGraphNode* Node = To->GetOwningNode();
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
		const UEdGraphPin* After = Next(Node->FindPin(S::PN_Then, EGPD_Output));
		if (!Node->IsNodeEnabled())
		{
			Fail(Node, TEXT("It's disabled. Enable it, or wire past it."));
		}
		else if (const UK2Node_VariableSet* Sets = Cast<UK2Node_VariableSet>(Node))
		{
			const FString Set = Variable(Node);
			Put(Node, Set + TEXT(" = ") + In(Node, Sets->GetVarName()) + TEXT(";"));
		}
		else if (IsDelay(Node))
		{
			const UK2Node_CallFunction* Waits = CastChecked<UK2Node_CallFunction>(Node);
			IsStream(Node) ? RunStream(Waits) : RunDelay(Waits);
			break;
		}
		else if (const UK2Node_CallFunction* Calls = Cast<UK2Node_CallFunction>(Node))
		{
			RunCall(Calls);
		}
		else if (const UK2Node_IfThenElse* Branch = Cast<UK2Node_IfThenElse>(Node))
		{
			After = RunChoice(Node, In(Node, S::PN_Condition), Branch->GetThenPin(), Branch->GetElsePin(), Stops);
		}
		else if (const UK2Node_DynamicCast* Casts = Cast<UK2Node_DynamicCast>(Node))
		{
			if (!Purr::IsSimulated(Casts->TargetType))
			{
				Fail(Node, TEXT("A simulated graph casts to the classes of simulated Actors and their simulated components."));
				break;
			}
			const FString Is = Keep(Casts->GetCastResultPin());
			Put(Node, FString::Printf(TEXT("%s = Cast<%s>(%s);"), *Is, *NameOf(Casts->TargetType), *In(Casts->GetCastSourcePin())));
			After = RunChoice(Node, Is, Node->FindPin(S::PN_Then), Node->FindPin(S::PN_CastFailed), Stops);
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
			for (int32 i = 0; i + 1 < Each.Num(); i++)
			{
				Run(Each[i], {});
			}
			After = Each.Num() ? Next(Each.Last()) : nullptr;
		}
		else if (Cast<UK2Node_SwitchEnum>(Node))
		{
			const TArray<const UEdGraphPin*> Arms = Ways(Node);
			const UEdGraphPin* Is = Node->FindPin(TEXT("Selection"));
			const UEdGraphPin* Meet = Arms.Num() ? Join(Arms) : nullptr;
			FStops Until = Stops;
			if (Meet)
			{
				Until.Add(Meet);
			}
			const FString Type = TypeName(Is->PinType), Of = In(Is);
			const TCHAR* Else = TEXT("");
			for (const UEdGraphPin* Arm : Arms)
			{
				if (Next(Arm) && !Until.Contains(Next(Arm)))
				{
					Put(Node, FString::Printf(TEXT("%sif (%s == %s::%s)"), Else, *Of, *Type, *Arm->PinName.ToString()));
					RunBlock(Node, Arm, Until);
					Else = TEXT("else ");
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
			if (bState && Gives.Num())
			{
				Fail(Node, TEXT("A state's pin runs in a method of its own, which gives nothing back: set a variable, and return it after the State Machine node."));
				break;
			}
			for (const UEdGraphPin* Pin : Gives.Num() > 1 ? Gives : TArray<const UEdGraphPin*>())
			{
				Put(Node, Purr::CodeName(Pin->PinName.ToString()) + TEXT(" = ") + In(Pin) + TEXT(";")); // A reference the caller gave
			}
			Put(Node, Gives.Num() == 1 ? TEXT("return ") + In(Gives[0]) + TEXT(";") : FString(TEXT("return;")));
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
		else if (Cast<UK2Node_MatchCommand>(Node))
		{
			Fail(Node, TEXT("It makes the Custom Event it's wired to a command, so it goes right after one, with nothing between."));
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
		To = After;
	}
	Running.SetNum(Had);
}

FString FPurrGraphWriter::Params(const UEdGraphNode* Node)
{
	TArray<FString> All;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction != EGPD_Output || IsExec(Pin) || Pin->ParentPin || Pin->PinType.PinCategory == S::PC_Delegate)
		{
			continue;
		}
		const FString Type = TypeName(Pin->PinType);
		if (Type.IsEmpty())
		{
			Fail(Node, FString::Printf(TEXT("The match can't take '%s', %s."), *Pin->GetDisplayName().ToString(), *S::TypeToText(Pin->PinType).ToString()));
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
	Run(From->FindPin(S::PN_Then, EGPD_Output), {});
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
			}
		}
	}
	if (Outputs.Num() > 1 || Gives.IsEmpty())
	{
		Gives = TEXT("void");
	}
	else
	{
		Outputs.Reset();
	}
	for (const FBPVariableDescription& Local : Entry->LocalVariables)
	{
		const FString Type = TypeName(Local.VarType), Name = Local.VarName.ToString();
		Locals.Add(FString::Printf(TEXT("%s %s = %s;"), *Type, *Purr::CodeName(Name), *Literal(Entry, Local.VarType, Local.DefaultValue, nullptr, Name)));
	}
	if (Over) // As C++ overrides it, which purr reads as the method itself (compiler/unreal/lex.c)
	{
		return Whole(Entry, TEXT("virtual ") + Gives + TEXT(" ") + Purr::CodeName(Graph->GetName()) + TEXT("_Implementation"), Outputs,
			Over->HasAnyFunctionFlags(FUNC_Const) ? TEXT(" const override") : TEXT(" override"));
	}
	return Whole(Entry, Gives + TEXT(" ") + Purr::CodeName(Graph->GetName()), Outputs);
}
