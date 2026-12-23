// Delay in a simulated graph. What's wired to one is a method of its own that waits (FMatchTask), handed the values of
// the nodes before it that it reads, and the Delay a property of the class: the task it started, so that one reached
// again while it counts is passed by, as in Unreal

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "PurrNames.h"

using S = UEdGraphSchema_K2;

bool FPurrGraphWriter::IsDelay(const UEdGraphNode* Node)
{
	const UK2Node_CallFunction* Calls = Cast<UK2Node_CallFunction>(Node);
	const FName Name = Calls ? Calls->FunctionReference.GetMemberName() : NAME_None;
	return IsStream(Node) || ((Name == TEXT("Delay") || Name == TEXT("RetriggerableDelay") || Name == TEXT("DelayUntilNextTick"))
		&& Calls->FunctionReference.GetMemberParentClass() == UKismetSystemLibrary::StaticClass());
}

bool FPurrGraphWriter::IsStream(const UEdGraphNode* Node)
{
	const UK2Node_CallFunction* Calls = Cast<UK2Node_CallFunction>(Node);
	const FName Name = Calls ? Calls->FunctionReference.GetMemberName() : NAME_None;
	return (Name == TEXT("LoadStreamLevel") || Name == TEXT("LoadStreamLevelBySoftObjectPtr") || Name == TEXT("UnloadStreamLevel") || Name == TEXT("UnloadStreamLevelBySoftObjectPtr"))
		&& Calls->FunctionReference.GetMemberParentClass() == UGameplayStatics::StaticClass();
}

FString FPurrGraphWriter::TaskOf(const UEdGraphNode* Delay)
{
	return TEXT("Waits_") + Purr::CodeName(Named(Delay));
}

// A value by the name the method that gives it has for it. (*Row1): a row of a Data Table, by a pointer to it (PurrGraphTables.cpp)
FString FPurrGraphWriter::Use(const FString& Name, const UEdGraphPin* Pin)
{
	const bool bRow = Name.StartsWith(TEXT("(*"));
	const FString Local = bRow ? Name.Mid(2, Name.Len() - 3) : Name, Type = TypeName(Pin->PinType);
	Methods[Current].Uses.Add(Local);
	Types.Add(Local, bRow ? TEXT("const ") + Type + TEXT("*") : Type);
	return Name;
}

void FPurrGraphWriter::RunDelay(const UK2Node_CallFunction* Node)
{
	const FName Name = Node->FunctionReference.GetMemberName();
	const UEdGraphPin* Seconds = Name == TEXT("DelayUntilNextTick") || IsStream(Node) ? nullptr : Node->FindPin(TEXT("Duration"), EGPD_Input);
	const bool bGiven = Seconds && Past(Seconds);
	const FString Task = TaskOf(Node), For = Seconds ? In(Seconds) : FString();
	if (Name == TEXT("RetriggerableDelay"))
	{
		Put(Node, Task + TEXT(".Cancel();"));
	}
	else
	{
		Put(Node, TEXT("if (!") + Task + TEXT(".IsRunning())"));
	}
	// One a wire comes back to is the one being written
	int32 To = Methods.IndexOfByPredicate([Node](const FPart& One) { return One.Delay == Node && One.bOpen; });
	const bool bNew = To == INDEX_NONE;
	if (bNew)
	{
		To = Methods.AddDefaulted();
		Methods[To].Delay = Node;
		Methods[To].Name = Task + Owner.NextWait(Node, Task);
	}
	Methods[Current].Calls.Add({ Lines.Num(), To });
	Put(Node, Task + TEXT(" = ") + Methods[To].Name + TEXT("(") + (bGiven ? For : FString())); // Finish has the rest
	if (!bNew)
	{
		return;
	}
	TArray<FLine> Before = MoveTemp(Lines);
	TArray<const UEdGraphNode*> Was = MoveTemp(Running);
	TMap<const UEdGraphNode*, FString> Loops = MoveTemp(Breaks); // Over by the time it goes on
	const int32 From = Current, Deep = Depth;
	Lines.Reset();
	Running.Reset();
	Breaks.Reset();
	Current = To;
	Depth = 1;
	Put(Node, !Seconds ? FString(TEXT("co_await Match::NextTick();")) : TEXT("co_await Match::Wait(") + (bGiven ? FString(TEXT("PurrSeconds")) : For) + TEXT(");"));
	Put(Node, Task + TEXT(" = FMatchTask();")); // It may be reached again from here on
	Run(Node->FindPin(S::PN_Then, EGPD_Output), {});
	Methods[To].bTimed = bGiven;
	Methods[To].bOpen = false;
	Methods[To].Lines = MoveTemp(Lines);
	Lines = MoveTemp(Before);
	Running = MoveTemp(Was);
	Breaks = MoveTemp(Loops);
	Current = From;
	Depth = Deep;
}

// What each method is handed, and the methods of this event's Delays, written after it
TArray<FPurrGraphWriter::FLine> FPurrGraphWriter::Finish()
{
	Methods[0].Lines = MoveTemp(Lines);
	auto Comes = [this](int32 From, int32 To)
	{
		TArray<int32> Open = { From };
		for (int32 i = 0; i < Open.Num(); i++)
		{
			for (const FPart::FCall& Call : Methods[Open[i]].Calls)
			{
				if (Call.To == To)
				{
					return true;
				}
				Open.AddUnique(Call.To);
			}
		}
		return false;
	};
	// One that a single method alone has is that method's. The rest begin in the event's own, and are handed on
	for (const FString& Name : Held)
	{
		int32 Only = INDEX_NONE, Count = 0;
		for (int32 i = 0; i < Methods.Num(); i++)
		{
			if (Methods[i].Uses.Contains(Name))
			{
				Only = i;
				Count++;
			}
		}
		const int32 Where = Count == 1 && !Comes(Only, Only) ? Only : 0;
		Methods[Where].Own.Add(Name);
		Methods[Where].Locals.Add(Types[Name] + TEXT(" ") + Name + TEXT(";"));
	}
	for (bool bMore = true; bMore;)
	{
		bMore = false;
		for (FPart& One : Methods)
		{
			for (const FPart::FCall& Call : One.Calls)
			{
				for (const FString& Name : Methods[Call.To].Uses.Array())
				{
					if (!Methods[Call.To].Own.Contains(Name) && !One.Uses.Contains(Name))
					{
						One.Uses.Add(Name);
						bMore = true;
					}
				}
			}
		}
	}
	TArray<FLine> After;
	for (int32 i = 0; i < Methods.Num(); i++)
	{
		FPart& One = Methods[i];
		for (const FPart::FCall& Call : One.Calls)
		{
			FString Given;
			for (const FString& Name : Methods[Call.To].Takes())
			{
				Given += TEXT(", ") + Name;
			}
			FString& Text = One.Lines[Call.Line].Text;
			Text += (Text.EndsWith(TEXT("(")) ? Given.RightChop(2) : Given) + TEXT(");");
		}
		if (i == 0)
		{
			continue;
		}
		TArray<FString> Params;
		if (One.bTimed)
		{
			Params.Add(TEXT("float PurrSeconds"));
		}
		for (const FString& Name : One.Takes())
		{
			Params.Add(Types[Name] + TEXT(" ") + Name);
		}
		After.Add({ TEXT("FMatchTask ") + One.Name + TEXT("(") + FString::Join(Params, TEXT(", ")) + TEXT(")"), One.Delay });
		After.Add({ TEXT("{"), One.Delay });
		for (const FString& Local : One.Locals)
		{
			After.Add({ TEXT("\t") + Local, One.Delay });
		}
		After.Append(One.Lines);
		After.Add({ TEXT("}"), One.Delay });
	}
	Locals.Append(Methods[0].Locals);
	Lines = MoveTemp(Methods[0].Lines);
	return After;
}

TArray<FString> FPurrGraphWriter::FPart::Takes() const
{
	TArray<FString> All;
	for (const FString& One : Uses)
	{
		if (!Own.Contains(One))
		{
			All.Add(One);
		}
	}
	All.Sort();
	return All;
}
