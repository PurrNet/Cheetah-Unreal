#include "PurrBlueprints.h"

#include "Algo/AnyOf.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Curves/CurveBase.h"
#include "Engine/DataAsset.h"
#include "Engine/DataTable.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_MacroInstance.h"
#include "K2Node_MatchCommand.h"
#include "K2Node_MatchEvent.h"
#include "K2Node_MatchViewCall.h"
#include "K2Node_PacketEvent.h"
#include "K2Node_StateMachine.h"
#include "K2Node_Timeline.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Engine/SCS_Node.h"
#include "Engine/TimelineTemplate.h"
#include "Engine/SimpleConstructionScript.h"
#include "NavLinkCustomComponent.h"
#include "NavModifierComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrAnimator.h"
#include "PurrAssetRows.h"
#include "PurrBodies.h"
#include "PurrBody.h"
#include "PurrWheel.h"
#include "PurrGraphShown.h"
#include "PurrGraphWriter.h"
#include "PurrMessages.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSaid.h"
#include "Simulated.h"
#include "SourceCodeNavigation.h"
#include "UObject/UObjectIterator.h"

namespace
{
	// The nodes that show an error or a warning of the last build's, for the next to take back
	TArray<TWeakObjectPtr<UEdGraphNode>> Marked;

	// Whether a USTRUCT's UPROPERTYs may name a class of the match's
	bool NamesClass(const FProperty* Type)
	{
		if (const FClassProperty* Class = CastField<FClassProperty>(Type)) return Purr::IsSimulated(Class->MetaClass);
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Type)) return NamesClass(Array->Inner);
		if (const FSetProperty* Set = CastField<FSetProperty>(Type)) return NamesClass(Set->ElementProp);
		if (const FMapProperty* Map = CastField<FMapProperty>(Type)) return NamesClass(Map->KeyProp) || NamesClass(Map->ValueProp);
		if (const FStructProperty* Struct = CastField<FStructProperty>(Type))
		{
			for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It)
			{
				if (NamesClass(*It))
				{
					return true;
				}
			}
		}
		return false;
	}

	// Each file's lines as they were last written, by the node each is of (NodeAt)
	TMap<FString, TArray<TWeakObjectPtr<const UEdGraphNode>>> LastWritten;

	UBlueprint* BlueprintOf(const UClass* Class)
	{
		return Purr::IsSimulated(Class) || Purr::IsAsset(Class) || FPurrBlueprints::IsLibrary(Class) ? Cast<UBlueprint>(Class->ClassGeneratedBy) : nullptr;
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
		auto Is = [Name](const UEdGraph* Graph) { return Graph->GetFName() == Name; };
		const TObjectPtr<UEdGraph>* Found = Blueprint->FunctionGraphs.FindByPredicate(Is);
		for (int32 k = 0; k < Blueprint->ImplementedInterfaces.Num() && !Found; k++)
		{
			Found = Blueprint->ImplementedInterfaces[k].Graphs.FindByPredicate(Is);
		}
		return Found ? Found->Get() : nullptr;
	}

	// A simulated C++ class's UFUNCTION(BlueprintNativeEvent) of that name, or a data asset's, which a Blueprint under it
	// overrides as C++ does, in Name_Implementation
	const UFunction* NativeEvent(const UClass* Class, FName Name)
	{
		while (BlueprintOf(Class)) // Past a Blueprint between them that overrides it too
		{
			Class = Class->GetSuperClass();
		}
		const UFunction* Function = Class ? Class->FindFunctionByName(Name) : nullptr;
		const UClass* Owner = Function ? Function->GetOwnerClass() : nullptr;
		return Owner && Function->HasAllFunctionFlags(FUNC_BlueprintEvent | FUNC_Native) && Owner->HasAnyClassFlags(CLASS_Native) &&
			(Purr::IsSimulated(Owner) || Purr::IsAsset(Owner)) ? Function : nullptr;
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

const UFunction* FPurrBlueprints::FaceEvent(const UClass* Class, FName Name)
{
	for (const UClass* Of = Class; Of; Of = Of->GetSuperClass())
	{
		for (const FImplementedInterface& One : Of->Interfaces)
		{
			const UFunction* Its = One.Class ? One.Class->FindFunctionByName(Name) : nullptr;
			if (Its && Its->HasAnyFunctionFlags(FUNC_BlueprintEvent) && FPurrGraphWriter::IsFace(One.Class))
			{
				return Its;
			}
		}
	}
	return nullptr;
}

const UFunction* FPurrBlueprints::Overridden(const UClass* Class, FName Name)
{
	const UFunction* Native = NativeEvent(Class, Name);
	return Native ? Native : FaceEvent(Class, Name);
}

bool FPurrBlueprints::MayCallParent(const UClass* Parent, FName Name)
{
	if (Parent->HasAnyClassFlags(CLASS_Native))
	{
		const UFunction* Its = Parent->FindFunctionByName(Name);
		return Its && Its->HasAllFunctionFlags(FUNC_BlueprintEvent | FUNC_Native) && (Purr::IsSimulated(Parent) || FPurrGraphWriter::IsFace(Parent));
	}
	return Purr::IsSimulated(Parent) && !Algo::AnyOf(SimulatedEvents, [Name](const FSimulatedEvent& Is) { return Name == Is.Name; });
}

// A Blueprint's own function or event that one of a class above it stands for, and any of an interface's that graphs call
bool FPurrBlueprints::NeedOverrides()
{
	TArray<FNeeded> More;
	for (const TPair<const UClass*, FWritten>& Class : Classes)
	{
		auto Take = [&](FName Name)
		{
			if (Has(Class.Key, Name) && !Known.Contains({ Class.Key, Name }) && !IsMachines(Class.Key, Name))
			{
				Known.Add({ Class.Key, Name });
				More.Add({ Class.Key, Name, nullptr });
			}
		};
		for (const TPair<const UClass*, FName>& Face : Faces)
		{
			const UFunction* Its = FaceEvent(Class.Key, Face.Value);
			if (Its && Its->GetOwnerClass()->GetAuthoritativeClass() == Face.Key)
			{
				Take(Face.Value);
			}
		}
		TArray<FName> Above;
		for (const TPair<const UClass*, FName>& Function : Known)
		{
			if (Class.Key != Function.Key && Class.Key->IsChildOf(Function.Key))
			{
				Above.Add(Function.Value);
			}
		}
		for (const FName& Name : Above)
		{
			Take(Name);
		}
	}
	More.Sort([](const FNeeded& A, const FNeeded& B) { return A.Class != B.Class ? A.Class->GetPathName() < B.Class->GetPathName() : A.Function.LexicalLess(B.Function); });
	Functions.Append(More);
	return More.Num() > 0;
}

// The match calls the method of the class an Actor is, as Blueprint does
void FPurrBlueprints::MarkOverrides()
{
	for (const TPair<const UClass*, FName>& Function : Known)
	{
		if (Overridden(Function.Key, Function.Value) || IsLibrary(Function.Key))
		{
			continue;
		}
		bool bAbove = false, bUnder = false;
		for (const TPair<const UClass*, FWritten>& Class : Classes)
		{
			const bool bHas = Class.Key != Function.Key && Known.Contains({ Class.Key, Function.Value });
			bAbove |= bHas && Function.Key->IsChildOf(Class.Key);
			bUnder |= bHas && Class.Key->IsChildOf(Function.Key);
		}
		FMethod* Method = Classes[Function.Key].Methods.FindByPredicate([&Function](const FMethod& One) { return One.Name == Function.Value; });
		if (Method && (bAbove || bUnder))
		{
			Method->Lines[0].Text = TEXT("virtual ") + Method->Lines[0].Text + (bAbove ? TEXT(" override") : TEXT(""));
		}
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
	if (On->bHasCompilerMessage && On->ErrorMsg == Why && Marked.Contains(On)) // A call of what changes two things is one mistake
	{
		return;
	}
	if (!On->bHasCompilerMessage || (bError && On->ErrorType != EMessageSeverity::Error)) // Its first is the one to mend first
	{
		On->bHasCompilerMessage = true;
		On->ErrorType = bError ? EMessageSeverity::Error : EMessageSeverity::Warning;
		On->ErrorMsg = Why;
		Marked.AddUnique(On);
		On->GetGraph()->NotifyNodeChanged(On);
	}
	const TGuardValue<const UEdGraphNode*> Linked(FPurrMessages::Of, Node);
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
	if (!Node) // What a struct made in the editor starts with, which no graph says
	{
		UE_LOG(LogPurr, Error, TEXT("%s"), *Why);
		return;
	}
	const UEdGraphNode* Drawn = FPurrGraphWriter::Real(Node); // One of Unreal's own macros is said on the node that is one
	SayOf(Drawn, Drawn == Node || !Drawn->IsA<UK2Node_MacroInstance>() ? Why
		: FString::Printf(TEXT("Its '%s': %s"), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString(), *Why), true);
}

bool FPurrBlueprints::Say(const FPurrSaid& Said) const
{
	const FNodes* Nodes = Said.File.IsEmpty() ? nullptr : Written.Find(FPaths::GetCleanFilename(Said.File));
	const int32 Line = Said.Line - 1;
	// The project's C++ may have a file of the name
	const UEdGraphNode* Node = Nodes && Nodes->IsValidIndex(Line) && FPaths::IsSamePath(FPaths::GetPath(Said.File), Place) ? (*Nodes)[Line].Node.Get() : nullptr;
	if (!Node)
	{
		return false;
	}
	if (!Said.bError && Said.Text.EndsWith(TEXT("is never used")))
	{
		return true; // An output with no wire, which is nothing to mend in a graph
	}
	FPurrSaid Why = Said; // The C++ it was written as says nothing to who drew it
	if (const FString& Own = (*Nodes)[Line].Why; Said.bError && !Own.IsEmpty() && Said.Code == TEXT("PUE0006"))
	{
		Why.Text = Own;
		Why.Notes.Reset();
	}
	else if (Said.Code == TEXT("PUR0001") || Said.Code == TEXT("PUR0002")) // One to report (compiler/src/common.c)
	{
		if (const FString Is = Said.Source.TrimStartAndEnd(); !Is.IsEmpty() && Is != FPurrGraphWriter::LeftOut)
		{
			Why.Text += LINE_TERMINATOR + Is; // The line to report
		}
	}
	SayOf(Node, Why.ToString(), Said.bError);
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
		FindReads(Class);
	}
}

bool FPurrBlueprints::MayRun(const UClass* Class, const UEdGraphNode* Node)
{
	if (const UK2Node_MatchEvent* Heard = Cast<UK2Node_MatchEvent>(Node))
	{
		return !Heard->bLocal;
	}
	const UK2Node_Event* Event = Cast<UK2Node_Event>(Node);
	if (!Event || UK2Node_MatchViewCall::Of(Event))
	{
		return false;
	}
	if (const UK2Node_MatchCommand* Asks = UK2Node_MatchCommand::Of(Event))
	{
		return !Asks->bLocal;
	}
	const FName Name = Event->GetFunctionName();
	return Event->IsA<UK2Node_CustomEvent>() || Algo::AnyOf(SimulatedEvents, [Name](const FSimulatedEvent& Is) { return Name == Is.Name; }) || Overridden(Class, Name);
}

// Before anything of the class is written, as what gives a value may be written long before what reads it
void FPurrBlueprints::FindReads(const UClass* Class)
{
	for (const UEdGraph* Page : Classes[Class].Blueprint->UbergraphPages)
	{
		TArray<UEdGraph*> Graphs = { const_cast<UEdGraph*>(Page) };
		Page->GetAllChildrenGraphs(Graphs);
		for (const UEdGraph* Graph : Graphs)
		{
			for (const UEdGraphNode* Node : Graph->Nodes)
			{
				const bool bMachine = Node && Node->IsA<UK2Node_StateMachine>();
				const bool bEvent = Node && MayRun(Class, Node);
				if (!Node || !Node->IsNodeEnabled() || !(bMachine || bEvent || Node->IsA<UK2Node_Timeline>()))
				{
					continue;
				}
				for (const UEdGraphPin* Pin : Node->Pins)
				{
					if (Pin->Direction == EGPD_Output && FPurrGraphWriter::IsExec(Pin) && (!bMachine || Pin->PinName != UEdGraphSchema_K2::PN_Then))
					{
						TSet<const UEdGraphNode*> Runs;
						if (bEvent)
						{
							Runs.Add(Node); // What it's handed it has
						}
						FPurrGraphWriter::Walk(Pin, Runs, Reads);
					}
				}
			}
		}
	}
}

void FPurrBlueprints::NeedTimeline(const UClass* Class, const UTimelineTemplate* Its, const UEdGraphNode* By)
{
	Add(Class);
	bool bHad = false;
	Timelines.Add(Its, &bHad);
	if (bHad)
	{
		return;
	}
	Playing.Add({ Class, Its });
	if (Its->bAutoPlay)
	{
		Fail(By, FString::Printf(TEXT("%s plays by itself as its Actor begins on each machine (AutoPlay), so it's that machine's and not the match's. Untick AutoPlay in the Timeline, and wire On Spawned (Simulated) to its Play."), *Its->GetVariableName().ToString()));
	}
}

// Each plays after the ticks of its class, or else of the nearest above it, and after the one before it by name. In Unreal an
// Actor's own components play in the frame its tick is in, and those of a later Tick Group after the physics
void FPurrBlueprints::OrderTimelines(const UClass* Class, FWritten& Of) const
{
	auto IsLate = [](const FTimeline& One) { return One.Its->TimelineTickGroup >= TG_PostPhysics; };
	Of.Timelines.Sort([&IsLate](const FTimeline& A, const FTimeline& B) { return IsLate(A) != IsLate(B) ? IsLate(B) : A.Tick < B.Tick; });
	FString Marks;
	auto After = [&Marks](const FString& What) { Marks += (Marks.IsEmpty() ? TEXT("After = ") : TEXT(", After = ")) + What; };
	for (const UClass* At = Class; Marks.IsEmpty() && Of.Timelines.Num() && BlueprintOf(At); At = At->GetSuperClass())
	{
		const UBlueprint* Blueprint = BlueprintOf(At);
		const FString Name = Purr::CodeName(*At) + TEXT("::");
		for (const TCHAR* Event : { TEXT("SimulatedTick"), TEXT("SimulatedTickWithOwner") })
		{
			if (FindEvent(Blueprint, Event))
			{
				After(Name + Event);
			}
		}
		for (const UK2Node_MatchEvent* Node : NodesOf<UK2Node_MatchEvent>(Blueprint))
		{
			if (Node->Hears == EMatchHeard::Input && !Node->bLocal)
			{
				After(Name + Node->MethodName().ToString());
			}
		}
	}
	for (const FTimeline& One : Of.Timelines)
	{
		if (IsLate(One))
		{
			After(TEXT("Stages::Physics"));
		}
		Of.Methods[One.Method].Lines[One.Line].Text = FString::Printf(TEXT("SIMULATE(%s) void %s()"), *Marks, *One.Tick);
		Marks.Reset();
		After(Purr::CodeName(*Class) + TEXT("::") + One.Tick);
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
	if (Event->IsA<UK2Node_PacketEvent>())
	{
		return ERuns::Machine;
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

void FPurrBlueprints::AddAssets(const UStruct* Type)
{
	for (TFieldIterator<FProperty> It(Type); It; ++It)
	{
		AddAssets(*It);
	}
}

void FPurrBlueprints::AddAssets(const FProperty* Property)
{
	if (const FArrayProperty* Array = CastField<FArrayProperty>(Property)) AddAssets(Array->Inner);
	else if (const FSetProperty* Set = CastField<FSetProperty>(Property)) AddAssets(Set->ElementProp);
	else if (const FMapProperty* Map = CastField<FMapProperty>(Property))
	{
		AddAssets(Map->KeyProp);
		AddAssets(Map->ValueProp);
	}
	else if (const FStructProperty* Struct = CastField<FStructProperty>(Property)) AddAssets(Struct->Struct);
	const FObjectProperty* Object = CastField<FObjectProperty>(Property);
	const UClass* Class = Object && !Object->IsA<FClassProperty>() ? Object->PropertyClass->GetAuthoritativeClass() : nullptr;
	if (!Purr::IsAsset(Class) || Class->IsChildOf(UCurveBase::StaticClass()) || Class == UDataAsset::StaticClass() || Class == UPrimaryDataAsset::StaticClass()) // No Blueprint is a curve's
	{
		return;
	}
	if (Class->IsChildOf(UDataTable::StaticClass()))
	{
		AddTables();
		return;
	}
	Add(Class);
	bool bHad = false;
	const UClass* Family = FPurrAssetRows::FamilyOf(Class);
	Families.Add(Family, &bHad);
	if (bHad)
	{
		return;
	}
	for (const UObject* One : FPurrAssetRows::Of(Family))
	{
		Add(One->GetClass());
		AddHeld(One->GetClass(), One);
		AddAssets(One->GetClass());
	}
}

// Which rows C++ asks for is known once it's read, after this: all of C++'s USTRUCTs, and one made in the editor where a graph
// names it
void FPurrBlueprints::AddTables()
{
	bool bHad = false;
	Families.Add(UDataTable::StaticClass(), &bHad);
	for (const FPurrAssetRows::FTable& One : bHad ? TArray<FPurrAssetRows::FTable>() : FPurrAssetRows::Tables())
	{
		if (One.Row && One.Row->IsNative())
		{
			AddRows(*One.Row);
		}
	}
}

void FPurrBlueprints::AddRows(const UScriptStruct& Row)
{
	bool bHad = false;
	Families.Add(&Row, &bHad);
	if (bHad)
	{
		return;
	}
	AddAssets(&Row);
	bool bNames = false; // Else its tables aren't loaded for this
	for (TFieldIterator<FProperty> It(&Row); It; ++It)
	{
		bNames |= NamesClass(*It);
	}
	for (const FPurrAssetRows::FTable& One : bNames ? FPurrAssetRows::Tables() : TArray<FPurrAssetRows::FTable>())
	{
		const UDataTable* Table = One.Row && One.Row->IsChildOf(&Row) ? One.Load() : nullptr;
		for (const TPair<FName, uint8*>& Its : Table ? Table->GetRowMap() : TMap<FName, uint8*>())
		{
			AddHeld(Table->GetRowStruct(), Its.Value);
		}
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
		if (const UK2Node_Event* Event = Shown->GetViewCall())
		{
			FMethod Method = { Event->GetFunctionName(), FPurrGraphWriter(*this).Shown(Shown) };
			Classes[Class].Methods.Add(MoveTemp(Method));
		}
	}
	for (const UK2Node_MatchEvent* Node : NodesOf<UK2Node_MatchEvent>(Blueprint))
	{
		const FString Name = Node->MethodName().ToString();
		const bool bTick = Node->Hears == EMatchHeard::Input;
		FPurrGraphWriter(*this).Says(Node, Node->Event, bTick);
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
	auto Write = [&](FName Name)
	{
		if (Has(Class, Name) && !IsMachines(Class, Name))
		{
			bool bHad = false;
			Known.Add({ Class, Name }, &bHad);
			if (!bHad)
			{
				Functions.Add({ Class, Name, nullptr });
			}
		}
	};
	for (TFieldIterator<UFunction> It(Class->GetSuperClass()); It; ++It)
	{
		if (NativeEvent(Class, It->GetFName()))
		{
			Write(It->GetFName());
		}
	}
	for (const UClass* Of = Class; Of; Of = Of->GetSuperClass()) // C++ may call a C++ interface's
	{
		for (const FImplementedInterface& One : Of->Interfaces)
		{
			for (TFieldIterator<UFunction> It(One.Class && One.Class->HasAnyClassFlags(CLASS_Native) && FPurrGraphWriter::IsFace(One.Class) ? One.Class.Get() : nullptr); It; ++It)
			{
				if (It->HasAnyFunctionFlags(FUNC_BlueprintEvent))
				{
					Write(It->GetFName());
				}
			}
		}
	}
}

void FPurrBlueprints::WriteFunction(const FNeeded& Needed)
{
	const UBlueprint* Blueprint = Classes[Needed.Class].Blueprint;
	const UEdGraph* Graph = FindFunction(Blueprint, Needed.Function);
	const UFunction* Over = Overridden(Needed.Class, Needed.Function);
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
	FString Has;
	for (const FImplementedInterface& One : Own->Interfaces)
	{
		if (FPurrGraphWriter::IsFace(One.Class) && !Own->GetSuperClass()->ImplementsInterface(One.Class))
		{
			Has += TEXT(", public ") + FPurrGraphWriter::NameOfFace(One.Class);
		}
	}
	Put(FString::Printf(TEXT("UCLASS() class %s : public %s%s"), *Purr::CodeName(*Own), *Purr::CodeName(*Own->GetSuperClass()), *Has));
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
	TMap<FString, FRemembered> Remembers = Class.Remembers;
	Remembers.KeySort(TLess<FString>());
	for (const TPair<FString, FRemembered>& One : Remembers)
	{
		Put(TEXT("	UPROPERTY() ") + One.Value.Type + TEXT(" ") + One.Key + TEXT(";"), One.Value.Node.Get());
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
			else if (Node->ComponentClass && Node->ComponentClass->IsChildOf(UPhysicsConstraintComponent::StaticClass()))
			{
				Put(FString::Printf(TEXT("	UPROPERTY() UPhysicsConstraintComponent* %s;"), *Purr::CodeName(Node->GetVariableName().ToString())));
			}
			else if (Node->ComponentClass && Node->ComponentClass->IsChildOf(USceneComponent::StaticClass())) // In the match where a graph asks where it is, moves it, or turns its collision off or on
			{
				Put(FString::Printf(TEXT("	UPROPERTY() %s* %s;"), FPurrBodies::TypeOf(Node->ComponentClass), *Purr::CodeName(Node->GetVariableName().ToString())));
			}
			else if (Node->ComponentClass && Node->ComponentClass->IsChildOf(UNavModifierComponent::StaticClass()))
			{
				Put(FString::Printf(TEXT("	UPROPERTY() UNavModifierComponent* %s;"), *Purr::CodeName(Node->GetVariableName().ToString())));
			}
			else if (Node->ComponentClass && Node->ComponentClass->IsChildOf(UNavLinkCustomComponent::StaticClass()))
			{
				Put(FString::Printf(TEXT("	UPROPERTY() UNavLinkCustomComponent* %s;"), *Purr::CodeName(Node->GetVariableName().ToString())));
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

void FPurrBlueprints::AddPlaced(UWorld* Level)
{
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
}

bool FPurrBlueprints::Knows(UWorld* Level) const
{
	FPurrBlueprints Its;
	Its.AddPlaced(Level);
	for (const TPair<const UClass*, FWritten>& One : Its.Classes)
	{
		if (!Classes.Contains(One.Key))
		{
			return false;
		}
	}
	return true;
}

bool FPurrBlueprints::Write(TConstArrayView<UWorld*> Levels, const FString& Folder)
{
	ON_SCOPE_EXIT
	{
		FPurrGraphWriter::Forget();
		FPurrGraphWriter::ForgetTypes();
	};
	FPurrGraphWriter::ForgetTypes();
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

	for (UWorld* Level : Levels)
	{
		AddPlaced(Level);
	}
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (Purr::IsSimulated(*It) && It->HasAnyClassFlags(CLASS_Native))
		{
			AddHeld(*It, It->GetDefaultObject());
			AddAssets(*It);
			AddParts(*It);
		}
	}
	while (Left.Num() || Functions.Num() || Playing.Num() || NeedOverrides())
	{
		if (Playing.Num())
		{
			const TPair<const UClass*, const UTimelineTemplate*> One = Playing.Pop();
			FPurrGraphWriter::WriteTimeline(*this, One.Key, One.Value);
			continue;
		}
		if (Functions.Num())
		{
			WriteFunction(Functions.Pop());
			continue;
		}
		if (Left.IsEmpty())
		{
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
		AddAssets(Class);
		AddParts(Class);
		WriteEvents(Class);
		WriteHeard(Class);
		WriteOverrides(Class);
	}
	for (TPair<const UClass*, FWritten>& Class : Classes)
	{
		OrderTimelines(Class.Key, Class.Value);
	}
	for (const TPair<const UTimelineTemplate*, const UEdGraphNode*>& Read : TracksRead)
	{
		if (!Played.Contains(Read.Key))
		{
			Fail(Read.Value, TEXT("A simulated graph reads this Timeline's tracks and none plays it, so each would stay 0. Wire its Play after a simulated event, as On Spawned (Simulated) is."));
		}
	}
	for (const UEdGraphPin* Pin : Wants)
	{
		if (!Gave.Contains(Pin))
		{
			Fail(Pin->GetOwningNode(), FString::Printf(TEXT("A simulated graph reads its '%s', and nothing of the match's runs this node, so there would be nothing there. Run it from a simulated event, or send the match what it gives here with a command."), *Pin->GetDisplayName().ToString()));
		}
	}
	FPurrShownGraphs Shown(*this);
	Shown.Write();
	// A machine is declared where its node runs: one whose node no simulated graph reaches isn't there to restart or read
	for (const TPair<const UEdGraphNode*, const UEdGraphNode*>& Call : MachineCalls)
	{
		if (!Machines.Contains(Call.Value))
		{
			Fail(Call.Key, TEXT("Its State Machine node never runs in the match: wire it after a simulated event, or into a function one calls."));
		}
	}
	MarkOverrides();

	Place = FPaths::ConvertRelativePathToFull(Folder);
	IFileManager::Get().DeleteDirectory(*Folder, false, true);
	auto Save = [&](const FString& Text, const FString& Name)
	{
		if (!FFileHelper::SaveStringToFile(Text, *(Folder / Name), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			bFailed = true;
			UE_LOG(LogPurr, Error, TEXT("Can't write %s. Check that the disk has room and the folder isn't read-only."), *(Folder / Name));
		}
	};
	for (TPair<const UClass*, FWritten>& Class : Classes)
	{
		// In the same order each time, so nothing is built again for it
		Class.Value.Methods.Sort([](const FMethod& A, const FMethod& B) { return A.Name.LexicalLess(B.Name); });
		const FString Name = Purr::CodeName(*Class.Key) + TEXT(".h");
		Save(Text(Class.Value, Written.Add(Name)), Name);
		TArray<TWeakObjectPtr<const UEdGraphNode>>& Lines = LastWritten.Add(Name);
		for (const FFrom& Line : Written[Name])
		{
			Lines.Add(Line.Node);
		}
	}
	if (Shown.Plain.Num())
	{
		const FString Name = TEXT("PurrPlainGraphs.h");
		FNodes& Nodes = Written.Add(Name);
		TArray<TWeakObjectPtr<const UEdGraphNode>>& Lines = LastWritten.Add(Name);
		FString Out;
		auto Put = [&](const FString& Line, const FLine* Of = nullptr)
		{
			Out += Line + TEXT("\n");
			Nodes.Add({ Of ? Of->Node : nullptr, Of ? Of->Why : FString() });
			Lines.Add(Nodes.Last().Node);
		};
		Put(TEXT("// What Blueprints that aren't simulated do to the match, for purr to refuse. Generated by the Cheetah plugin. Do not edit."));
		Put(TEXT("class UPurrPlainGraphs : public UObject"));
		Put(TEXT("{"));
		Put(TEXT("	void PurrEventGraph()"));
		Put(TEXT("	{"));
		for (const FLine& Line : Shown.Plain)
		{
			Put(TEXT("	") + Line.Text, &Line);
		}
		Put(TEXT("	}"));
		Put(TEXT("};"));
		Save(Out, Name);
	}
	if (const FString Types = FPurrGraphWriter(*this).EditorTypes(); !Types.IsEmpty())
	{
		Save(Types, TEXT("PurrTypes.h"));
	}
	return !bFailed;
}

const UEdGraphNode* FPurrBlueprints::NodeAt(const FString& File, int32 Line)
{
	const TArray<TWeakObjectPtr<const UEdGraphNode>>* Lines = LastWritten.Find(File);
	return Lines && Lines->IsValidIndex(Line - 1) ? (*Lines)[Line - 1].Get() : nullptr;
}
