#include "PurrBlueprints.h"

#include "Algo/AnyOf.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MatchCommand.h"
#include "K2Node_MatchEvent.h"
#include "K2Node_MatchViewCall.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "PurrAnimator.h"
#include "PurrBody.h"
#include "PurrWheel.h"
#include "PurrGraphShown.h"
#include "PurrGraphWriter.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "Simulated.h"
#include "SourceCodeNavigation.h"
#include "UObject/UObjectIterator.h"

namespace
{
	// The nodes that show an error or a warning of the last build's, for the next to take back
	TArray<TWeakObjectPtr<UEdGraphNode>> Marked;

	// Each file's lines as they were last written, by the node each is of (NodeAt)
	TMap<FString, TArray<TWeakObjectPtr<const UEdGraphNode>>> LastWritten;

	UBlueprint* BlueprintOf(const UClass* Class)
	{
		return Purr::IsSimulated(Class) || FPurrBlueprints::IsLibrary(Class) ? Cast<UBlueprint>(Class->ClassGeneratedBy) : nullptr;
	}

	struct FSimulatedEvent
	{
		const TCHAR* Name;
		const TCHAR* Mark;
		const TCHAR* More; // In its brackets, beside After
	};
	constexpr FSimulatedEvent SimulatedEvents[] = {
		{ TEXT("SimulatedTick"), TEXT("SIMULATE"), TEXT("") },
		{ TEXT("SimulatedTickWithOwner"), TEXT("SIMULATE"), TEXT("WithOwner") },
		{ TEXT("OnSpawned"), TEXT("ON"), TEXT("Spawned") },
		{ TEXT("OnMatchDestroyed"), TEXT("ON"), TEXT("Destroyed") },
		{ TEXT("OnPlayerJoined"), TEXT("ON"), TEXT("PlayerJoined") },
		{ TEXT("OnPlayerLeft"), TEXT("ON"), TEXT("PlayerLeft") },
	};

	// One with nothing wired to it does nothing, and is no one's
	const UK2Node_Event* FindEvent(const UBlueprint* Blueprint, FName Name)
	{
		for (const UEdGraph* Graph : Blueprint->UbergraphPages)
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				const UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
				const UEdGraphPin* Then = Event && Event->IsNodeEnabled() && Event->GetFunctionName() == Name ? Event->FindPin(UEdGraphSchema_K2::PN_Then) : nullptr;
				if (Then && Then->LinkedTo.Num())
				{
					return Event;
				}
			}
		}
		return nullptr;
	}

	template <typename T>
	TArray<const T*> NodesOf(const UBlueprint* Blueprint)
	{
		TArray<const T*> All;
		for (const UEdGraph* Graph : Blueprint->UbergraphPages)
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				const T* Is = Cast<T>(Node);
				const UEdGraphPin* Then = Is && Is->IsNodeEnabled() ? Is->FindPin(UEdGraphSchema_K2::PN_Then) : nullptr;
				if (Then && Then->LinkedTo.Num())
				{
					All.Add(Is);
				}
			}
		}
		return All;
	}

	// What a Blueprint's own simulated graphs hear of one event, the topmost first, as they run
	TArray<const UK2Node_MatchEvent*> HearersOf(const UBlueprint* Blueprint, const UK2Node_MatchEvent& What)
	{
		TArray<const UK2Node_MatchEvent*> All = NodesOf<UK2Node_MatchEvent>(Blueprint);
		All.RemoveAll([&What](const UK2Node_MatchEvent* Node) { return Node->bLocal || !Node->HearsWhat(What); });
		All.StableSort([](const UK2Node_MatchEvent& A, const UK2Node_MatchEvent& B) { return A.NodePosY != B.NodePosY ? A.NodePosY < B.NodePosY : A.NodePosX < B.NodePosX; });
		return All;
	}

	const UEdGraph* FindFunction(const UBlueprint* Blueprint, FName Name)
	{
		const TObjectPtr<UEdGraph>* Found = Blueprint->FunctionGraphs.FindByPredicate([Name](const UEdGraph* Graph) { return Graph->GetFName() == Name; });
		return Found ? Found->Get() : nullptr;
	}

	// A simulated C++ class's UFUNCTION(BlueprintNativeEvent) of that name, which a Blueprint under it overrides as C++ does,
	// in Name_Implementation (pick f1 of notes/unreal/surface.md)
	const UFunction* NativeEvent(const UClass* Class, FName Name)
	{
		while (BlueprintOf(Class)) // Past a Blueprint between them that overrides it too
		{
			Class = Class->GetSuperClass();
		}
		const UFunction* Function = Class ? Class->FindFunctionByName(Name) : nullptr;
		const UClass* Owner = Function ? Function->GetOwnerClass() : nullptr;
		return Owner && Function->HasAllFunctionFlags(FUNC_BlueprintEvent | FUNC_Native) && Owner->HasAnyClassFlags(CLASS_Native) &&
			Purr::IsSimulated(Owner) ? Function : nullptr;
	}

	// Whether a C++ method is marked as this machine's, which Unreal has no word of: read where purr reads it
	bool IsMarkedLocal(const UFunction* Function)
	{
		FString Header, Text;
		if (!FSourceCodeNavigation::FindClassHeaderPath(Function->GetOwnerClass(), Header) || !FFileHelper::LoadFileToString(Text, *Header))
		{
			return false;
		}
		const FRegexPattern Form(TEXT("\\b(?:VIEW_CALL\\s*\\([^()]*\\)|(?:ON|ON_CHANGED|COMMAND)\\s*\\([^()]*\\bLocal\\b[^()]*\\))\\s*UFUNCTION\\s*\\((?:[^()]|\\([^()]*\\))*\\)[^;{}()]*\\b")
			+ Function->GetName() + TEXT("\\s*\\("));
		return FRegexMatcher(Form, Text).FindNext();
	}

	// One this machine plays, though simulated graphs may call it: a Custom Event with a Match View Call node, or C++'s
	// VIEW_CALL() or Local handler, and what overrides either
	bool IsMachines(const UClass* Class, FName Name)
	{
		for (const UClass* Of = Class; const UBlueprint* Blueprint = BlueprintOf(Of); Of = Of->GetSuperClass())
		{
			if (UK2Node_MatchViewCall::Of(FindEvent(Blueprint, Name)))
			{
				return true;
			}
		}
		const UFunction* Native = NativeEvent(Class, Name);
		return Native && IsMarkedLocal(Native);
	}
}

bool FPurrBlueprints::IsLibrary(const UClass* Class)
{
	const UBlueprint* Blueprint = Class ? Cast<UBlueprint>(Class->ClassGeneratedBy) : nullptr;
	return Blueprint && Blueprint->BlueprintType == BPTYPE_FunctionLibrary;
}

void FPurrBlueprints::SayOf(const UEdGraphNode* Node, const FString& Why, bool bError)
{
	UEdGraphNode* On = const_cast<UEdGraphNode*>(Node);
	if (!On->bHasCompilerMessage || (bError && On->ErrorType != EMessageSeverity::Error)) // Its first is the one to mend first
	{
		On->bHasCompilerMessage = true;
		On->ErrorType = bError ? EMessageSeverity::Error : EMessageSeverity::Warning;
		On->ErrorMsg = Why;
		Marked.AddUnique(On);
		On->GetGraph()->NotifyNodeChanged(On);
	}
	const FString Said = FString::Printf(TEXT("%s, %s, node '%s': %s"), *GetNameSafe(FBlueprintEditorUtils::FindBlueprintForNode(Node)), *Node->GetGraph()->GetName(),
		*Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" ")), *Why);
	if (bError)
	{
		UE_LOG(LogPurr, Error, TEXT("%s"), *Said);
	}
	else
	{
		UE_LOG(LogPurr, Warning, TEXT("%s"), *Said);
	}
}

void FPurrBlueprints::Fail(const UEdGraphNode* Node, const FString& Why) const
{
	bFailed = true;
	const UEdGraphNode* Drawn = FPurrGraphWriter::Real(Node); // One of Unreal's own macros is said on the node that is one
	SayOf(Drawn, Drawn == Node || !Drawn->IsA<UK2Node_MacroInstance>() ? Why
		: FString::Printf(TEXT("Its '%s': %s"), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString(), *Why), true);
}

bool FPurrBlueprints::Say(const FString& Whole) const
{
	// E:/Game/Intermediate/PurrBlueprints/BP_Hero_1234.h:12:5: error: PUE0005: ..., or (12,5) from the build after it
	const FRegexPattern Form(TEXT("^.*PurrBlueprints[/\\\\]([^:(/\\\\]+\\.h)[(:](\\d+)[,:]\\d+\\)?: (error|warning): ([^\\r\\n]*)"));
	FRegexMatcher Found(Form, Whole);
	const FNodes* Nodes = Found.FindNext() ? Written.Find(Found.GetCaptureGroup(1)) : nullptr;
	const int32 Line = Nodes ? FCString::Atoi(*Found.GetCaptureGroup(2)) - 1 : INDEX_NONE;
	const UEdGraphNode* Node = Nodes && Nodes->IsValidIndex(Line) ? (*Nodes)[Line].Node.Get() : nullptr;
	if (!Node)
	{
		return false;
	}
	FString Why = Found.GetCaptureGroup(4);
	const bool bError = Found.GetCaptureGroup(3) == TEXT("error");
	if (!bError && Why.EndsWith(TEXT("is never used")))
	{
		return true; // An output with no wire, which is nothing to mend in a graph
	}
	const FString& Own = (*Nodes)[Line].Why;
	if (bError && !Own.IsEmpty() && Why.RemoveFromStart(TEXT("PUE0006: ")))
	{
		SayOf(Node, TEXT("PUE0006: ") + Own, true);
		return true;
	}
	TArray<FString> Lines;
	Whole.ParseIntoArrayLines(Lines);
	FString Bar, Drawn;
	if (Why.StartsWith(TEXT("PUE0000: ")) && Lines.IsValidIndex(1) && Lines[1].Split(TEXT("| "), &Bar, &Drawn))
	{
		Why += LINE_TERMINATOR + Drawn.TrimStartAndEnd(); // The line to report
	}
	for (FString& More : Lines) // The C++ it was written as says nothing to who drew it
	{
		More.TrimStartInline();
		if (More.RemoveFromStart(TEXT("= note: ")))
		{
			Why += LINE_TERMINATOR + More;
		}
	}
	SayOf(Node, Why, bError);
	return true;
}

void FPurrBlueprints::Add(const UClass* Class)
{
	for (; UBlueprint* Blueprint = BlueprintOf(Class); Class = Class->GetSuperClass())
	{
		if (Classes.Contains(Class))
		{
			return;
		}
		Classes.Add(Class).Blueprint = Blueprint;
		Left.Add(Class);
	}
}

void FPurrBlueprints::Need(const UClass* Class, FName Function, const UEdGraphNode* By)
{
	Add(Class);
	if (IsMachines(Class, Function))
	{
		return; // Declared where it is one
	}
	for (; const UBlueprint* Blueprint = BlueprintOf(Class); Class = Class->GetSuperClass())
	{
		if (UK2Node_MatchCommand::Of(FindEvent(Blueprint, Function)))
		{
			Fail(By, TEXT("It's a command, which this machine asks of the match. Here, already in the match, put what it does in a function, and call that from both."));
			return;
		}
		if (FindFunction(Blueprint, Function) || FindEvent(Blueprint, Function))
		{
			bool bHad = false;
			Known.Add({ Class, Function }, &bHad);
			if (!bHad)
			{
				Functions.Add({ Class, Function, By });
			}
			return;
		}
	}
}

bool FPurrBlueprints::Has(const UClass* Class, FName Function) const
{
	const UBlueprint* Blueprint = BlueprintOf(Class);
	return Blueprint && (FindFunction(Blueprint, Function) || FindEvent(Blueprint, Function));
}

const UEdGraphNode* FPurrBlueprints::EntryOf(const UClass* Class, FName Function)
{
	const UBlueprint* Blueprint = BlueprintOf(Class);
	const UEdGraph* Graph = Blueprint ? FindFunction(Blueprint, Function) : nullptr;
	const TObjectPtr<UEdGraphNode>* Entry = Graph ? Graph->Nodes.FindByPredicate([](const UEdGraphNode* Node) { return Cast<UK2Node_FunctionEntry>(Node) != nullptr; }) : nullptr;
	return Entry ? Entry->Get() : Blueprint ? FindEvent(Blueprint, Function) : nullptr;
}

FPurrBlueprints::ERuns FPurrBlueprints::WhoRuns(const UClass* Class, const UEdGraphNode* Event) const
{
	if (const UK2Node_MatchEvent* Heard = Cast<UK2Node_MatchEvent>(Event))
	{
		return Heard->bLocal ? ERuns::Machine : ERuns::Match;
	}
	const FName Name = CastChecked<UK2Node_Event>(Event)->GetFunctionName();
	const bool bMatch = Known.Contains({ Class, Name }) || Algo::AnyOf(SimulatedEvents, [Name](const FSimulatedEvent& Is) { return Name == Is.Name; });
	const UK2Node_MatchCommand* Asks = UK2Node_MatchCommand::Of(Event);
	return bMatch ? ERuns::Match : Asks && !Asks->bLocal ? ERuns::Sent : ERuns::Machine;
}

void FPurrBlueprints::AddHeld(const UStruct* Type, const void* In)
{
	for (TPropertyValueIterator<FClassProperty> It(Type, In); It; ++It)
	{
		Add(Cast<UClass>(It.Key()->GetObjectPropertyValue(It.Value())));
	}
}

void FPurrBlueprints::AddParts(const UClass* Class)
{
	if (!Class->IsChildOf(ASimulatedActor::StaticClass()))
	{
		return;
	}
	AActor::ForEachComponentOfActorClassDefault<USimulatedComponent>(const_cast<UClass*>(Class), [this](const USimulatedComponent* Part)
	{
		Add(Part->GetClass());
		AddHeld(Part->GetClass(), Part);
		return true;
	});
}

void FPurrBlueprints::WriteEvents(const UClass* Class)
{
	for (const FSimulatedEvent& Event : SimulatedEvents)
	{
		const UK2Node_Event* Node = FindEvent(Classes[Class].Blueprint, Event.Name);
		if (!Node)
		{
			continue;
		}
		FString Mark = Event.More;
		// The Blueprint it derives from has its own turn first
		for (const UClass* Of = Class->GetSuperClass(); const UBlueprint* Parent = BlueprintOf(Of); Of = Of->GetSuperClass())
		{
			if (FindEvent(Parent, Event.Name))
			{
				Mark += (Mark.IsEmpty() ? TEXT("") : TEXT(", ")) + FString::Printf(TEXT("After = %s::%s"), *Purr::CodeName(*Of), Event.Name);
				break;
			}
		}
		FMethod Method = { Event.Name, FPurrGraphWriter(*this).Event(Node, FString::Printf(TEXT("%s(%s) void %s"), Event.Mark, *Mark, Event.Name)) };
		Classes[Class].Methods.Add(MoveTemp(Method));
	}
}

void FPurrBlueprints::WriteHeard(const UClass* Class)
{
	const UBlueprint* Blueprint = Classes[Class].Blueprint;
	for (const UK2Node_MatchCommand* Command : NodesOf<UK2Node_MatchCommand>(Blueprint))
	{
		if (const UK2Node_CustomEvent* Event = Command->GetCommand()) // Else the Blueprint doesn't compile, and says why
		{
			FMethod Method = { Event->CustomFunctionName, FPurrGraphWriter(*this).Command(Command) };
			Classes[Class].Methods.Add(MoveTemp(Method));
		}
	}
	for (const UK2Node_MatchViewCall* Shown : NodesOf<UK2Node_MatchViewCall>(Blueprint))
	{
		if (const UK2Node_CustomEvent* Event = Shown->GetViewCall())
		{
			FMethod Method = { Event->CustomFunctionName, FPurrGraphWriter(*this).Shown(Shown) };
			Classes[Class].Methods.Add(MoveTemp(Method));
		}
	}
	for (const UK2Node_MatchEvent* Node : NodesOf<UK2Node_MatchEvent>(Blueprint))
	{
		const FString Name = Node->MethodName().ToString();
		const bool bTick = Node->Hears == EMatchHeard::Input;
		const TCHAR* On = Node->Hears == EMatchHeard::Changed ? TEXT("ON_CHANGED") : TEXT("ON");
		FString Mark = bTick ? FString() : Node->EventName();
		auto AddMark = [&Mark](const FString& More) { Mark += (Mark.IsEmpty() ? TEXT("") : TEXT(", ")) + More; };
		if (Node->bWithOwner)
		{
			AddMark(TEXT("WithOwner"));
		}
		if (Node->bLocal)
		{
			Mark += Node->bVerified ? TEXT(", Local, Verified") : TEXT(", Local");
			FMethod Method = { Node->MethodName(), FPurrGraphWriter(*this).Heard(Node, FString::Printf(TEXT("%s(%s) UFUNCTION() void %s"), On, *Mark, *Name)) };
			Classes[Class].Methods.Add(MoveTemp(Method));
			continue;
		}
		// After the one above it, or the last of the Blueprint it derives from
		const TArray<const UK2Node_MatchEvent*> Mine = HearersOf(Blueprint, *Node);
		const int32 At = Mine.Find(Node);
		if (At > 0)
		{
			AddMark(FString::Printf(TEXT("After = %s::%s"), *Purr::CodeName(*Class), *Mine[At - 1]->MethodName().ToString()));
		}
		for (const UClass* Of = At ? nullptr : Class->GetSuperClass(); const UBlueprint* Parent = BlueprintOf(Of); Of = Of->GetSuperClass())
		{
			const TArray<const UK2Node_MatchEvent*> Theirs = HearersOf(Parent, *Node);
			if (Theirs.Num())
			{
				AddMark(FString::Printf(TEXT("After = %s::%s"), *Purr::CodeName(*Of), *Theirs.Last()->MethodName().ToString()));
				break;
			}
		}
		FMethod Method = { Node->MethodName(), FPurrGraphWriter(*this).Event(Node, FString::Printf(TEXT("%s(%s) void %s"), bTick ? TEXT("SIMULATE") : On, *Mark, *Name)) };
		Classes[Class].Methods.Add(MoveTemp(Method));
	}
}

void FPurrBlueprints::WriteOverrides(const UClass* Class)
{
	const UBlueprint* Blueprint = Classes[Class].Blueprint;
	for (TFieldIterator<UFunction> It(Class->GetSuperClass()); It; ++It)
	{
		const FName Name = It->GetFName();
		if (!NativeEvent(Class, Name) || (!FindFunction(Blueprint, Name) && !FindEvent(Blueprint, Name)) || IsMachines(Class, Name))
		{
			continue;
		}
		bool bHad = false;
		Known.Add({ Class, Name }, &bHad);
		if (!bHad)
		{
			Functions.Add({ Class, Name, nullptr });
		}
	}
}

void FPurrBlueprints::WriteFunction(const FNeeded& Needed)
{
	const UBlueprint* Blueprint = Classes[Needed.Class].Blueprint;
	const UEdGraph* Graph = FindFunction(Blueprint, Needed.Function);
	const UFunction* Over = NativeEvent(Needed.Class, Needed.Function);
	const FString Name = Purr::CodeName(Needed.Function.ToString());
	const FString Tail = !Over ? FString() : Over->HasAnyFunctionFlags(FUNC_Const) ? TEXT(" const override") : TEXT(" override");
	FMethod Method = { Needed.Function, Graph ? FPurrGraphWriter(*this).Function(Graph, Over)
		: FPurrGraphWriter(*this).Event(FindEvent(Blueprint, Needed.Function), Over ? TEXT("virtual void ") + Name + TEXT("_Implementation") : TEXT("void ") + Name, Tail) };
	Classes[Needed.Class].Methods.Add(MoveTemp(Method));
}

FString FPurrBlueprints::NextWait(const UEdGraphNode* Delay, const FString& Task)
{
	const UClass* Class = FBlueprintEditorUtils::FindBlueprintForNodeChecked(Delay)->GeneratedClass;
	return FString::Printf(TEXT("_%d"), ++Classes[Class].Waits.FindOrAdd(Task));
}

FString FPurrBlueprints::Text(const FWritten& Class, FNodes& Nodes) const
{
	const UClass* Own = Class.Blueprint->GeneratedClass;
	FString Out;
	auto Put = [&](const FString& Line, const UEdGraphNode* Node = nullptr, const FString& Why = FString())
	{
		Out += Line + TEXT("\n");
		Nodes.Add({ Node, Why });
	};
	Put(FString::Printf(TEXT("// Generated from the Blueprint %s by the Cheetah plugin. Do not edit: edit the Blueprint."), *Class.Blueprint->GetPathName()));
	Put(FString::Printf(TEXT("UCLASS() class %s : public %s"), *Purr::CodeName(*Own), *Purr::CodeName(*Own->GetSuperClass())));
	Put(TEXT("{"));
	Put(TEXT("	GENERATED_BODY()"));
	Put(TEXT("public:"));
	for (const FBPVariableDescription& Variable : Class.Blueprint->NewVariables)
	{
		const bool bAction = FPurrGraphWriter::IsAction(Variable.VarType);
		const FString Type = bAction ? FString(TEXT("UInputAction*")) : FPurrGraphWriter::TypeName(Variable.VarType);
		// A Transient one, and one of a type only Unreal has, is this machine's
		const bool bLocal = (Variable.PropertyFlags & CPF_Transient) || Type.IsEmpty();
		Put(FString::Printf(TEXT("	%s%s %s;"), bLocal ? TEXT("") : TEXT("UPROPERTY() "), Type.IsEmpty() ? TEXT("FUnrealOnly") : *Type, *Purr::CodeName(Variable.VarName.ToString())));
	}
	TArray<FString> Waits;
	Class.Waits.GetKeys(Waits);
	Waits.Sort();
	for (const FString& Wait : Waits)
	{
		Put(TEXT("	UPROPERTY() FMatchTask ") + Wait + TEXT(";"));
	}
	TArray<FString> Timers = Class.Timers.Array();
	Timers.Sort();
	for (const FString& Timer : Timers)
	{
		Put(TEXT("	UPROPERTY() FTimerHandle ") + Timer + TEXT(";"));
	}
	TMap<FString, FString> Remembers = Class.Remembers;
	Remembers.KeySort(TLess<FString>());
	for (const TPair<FString, FString>& One : Remembers)
	{
		Put(TEXT("	UPROPERTY() ") + One.Value + TEXT(" ") + One.Key + TEXT(";"));
	}
	if (const USimpleConstructionScript* Made = Class.Blueprint->SimpleConstructionScript)
	{
		for (const USCS_Node* Node : Made->GetAllNodes())
		{
			if (Node->ComponentClass && Node->ComponentClass->IsChildOf(UPurrBodyComponent::StaticClass()))
			{
				Put(FString::Printf(TEXT("	UPROPERTY() UPurrBodyComponent* %s;"), *Purr::CodeName(Node->GetVariableName().ToString())));
			}
			else if (Node->ComponentClass && Node->ComponentClass->IsChildOf(UPurrAnimatorComponent::StaticClass()))
			{
				Put(FString::Printf(TEXT("	UPROPERTY() UPurrAnimatorComponent* %s;"), *Purr::CodeName(Node->GetVariableName().ToString())));
			}
			else if (Node->ComponentClass && Node->ComponentClass->IsChildOf(UPurrWheelComponent::StaticClass()))
			{
				Put(FString::Printf(TEXT("	UPROPERTY() UPurrWheelComponent* %s;"), *Purr::CodeName(Node->GetVariableName().ToString())));
			}
			else if (Node->ComponentClass && Node->ComponentClass->IsChildOf(USimulatedComponent::StaticClass()))
			{
				Put(FString::Printf(TEXT("	UPROPERTY() %s* %s;"), *Purr::CodeName(*Node->ComponentClass), *Purr::CodeName(Node->GetVariableName().ToString())));
			}
		}
	}
	for (const FMethod& Method : Class.Methods)
	{
		for (const FLine& Line : Method.Lines)
		{
			Put(TEXT("	") + Line.Text, Line.Node.Get(), Line.Why);
		}
	}
	Put(TEXT("};"));
	return Out;
}

bool FPurrBlueprints::Write(UWorld* Level, const FString& Folder)
{
	ON_SCOPE_EXIT
	{
		FPurrGraphWriter::Forget();
	};
	for (const TWeakObjectPtr<UEdGraphNode>& Node : Marked)
	{
		if (UEdGraphNode* On = Node.Get())
		{
			On->ClearCompilerMessage();
			On->ErrorMsg.Reset();
			On->GetGraph()->NotifyNodeChanged(On);
		}
	}
	Marked.Reset();

	for (TActorIterator<ASimulatedActor> Actor(Level); Actor; ++Actor)
	{
		Add(Actor->GetClass());
		AddHeld(Actor->GetClass(), *Actor);
		Actor->ForEachComponent<USimulatedComponent>(false, [this](const USimulatedComponent* Part)
		{
			Add(Part->GetClass());
			AddHeld(Part->GetClass(), Part);
		});
	}
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (Purr::IsSimulated(*It) && It->HasAnyClassFlags(CLASS_Native))
		{
			AddHeld(*It, It->GetDefaultObject());
			AddParts(*It);
		}
	}
	while (Left.Num() || Functions.Num())
	{
		if (Functions.Num())
		{
			WriteFunction(Functions.Pop());
			continue;
		}
		const UClass* Class = Left.Pop();
		UBlueprint* Blueprint = Classes[Class].Blueprint;
		if (Blueprint->Status == BS_Error)
		{
			bFailed = true;
			UE_LOG(LogPurr, Error, TEXT("%s doesn't compile. Open it, mend what its Compiler Results say, and press Play again."), *Blueprint->GetName());
			continue;
		}
		AddHeld(Class, Class->GetDefaultObject());
		AddParts(Class);
		WriteEvents(Class);
		WriteHeard(Class);
		WriteOverrides(Class);
	}
	FPurrShownGraphs(*this).Write();
	// A machine is declared where its node runs: one whose node no simulated graph reaches isn't there to restart or read
	for (const TPair<const UEdGraphNode*, const UEdGraphNode*>& Call : MachineCalls)
	{
		if (!Machines.Contains(Call.Value))
		{
			Fail(Call.Key, TEXT("Its State Machine node never runs in the match: wire it after a simulated event, or into a function one calls."));
		}
	}
	// Every method is its class's own in the match, so one that another stands in for would be the wrong one
	for (const TPair<const UClass*, FName>& Function : Known)
	{
		for (const TPair<const UClass*, FWritten>& Class : Classes)
		{
			// A C++ native event's overrides are virtual methods, which the match does choose between
			const UEdGraph* Other = Class.Key != Function.Key && Class.Key->IsChildOf(Function.Key) && !NativeEvent(Function.Key, Function.Value)
				? FindFunction(Class.Value.Blueprint, Function.Value) : nullptr;
			if (Other && Other->Nodes.Num())
			{
				Fail(Other->Nodes[0], FString::Printf(TEXT("%s overrides %s's, which simulated graphs call: the match can't choose between the two yet. Give it a name of its own."),
					*Function.Value.ToString(), *Classes[Function.Key].Blueprint->GetName()));
			}
		}
	}

	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	for (TPair<const UClass*, FWritten>& Class : Classes)
	{
		// In the same order each time, so nothing is built again for it
		Class.Value.Methods.Sort([](const FMethod& A, const FMethod& B) { return A.Name.LexicalLess(B.Name); });
		const FString Name = Purr::CodeName(*Class.Key) + TEXT(".h");
		if (!FFileHelper::SaveStringToFile(Text(Class.Value, Written.Add(Name)), *(Folder / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			bFailed = true;
			UE_LOG(LogPurr, Error, TEXT("Can't write %s. Check that the disk has room and the folder isn't read-only."), *(Folder / Name));
		}
		TArray<TWeakObjectPtr<const UEdGraphNode>>& Lines = LastWritten.Add(Name);
		for (const FFrom& Line : Written[Name])
		{
			Lines.Add(Line.Node);
		}
	}
	return !bFailed;
}

const UEdGraphNode* FPurrBlueprints::NodeAt(const FString& File, int32 Line)
{
	const TArray<TWeakObjectPtr<const UEdGraphNode>>* Lines = LastWritten.Find(File);
	return Lines && Lines->IsValidIndex(Line - 1) ? (*Lines)[Line - 1].Get() : nullptr;
}
