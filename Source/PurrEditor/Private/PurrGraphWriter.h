#pragma once

#include "K2Node_Event.h"
#include "PurrBlueprints.h"

struct FEdGraphPinType;
class UEdGraphPin;
class UK2Node_CallFunction;
class UK2Node_MatchCommand;
class UK2Node_MatchEvent;
class UK2Node_MatchViewCall;
class UK2Node_StateMachine;

/** One simulated graph of a Blueprint as a C++ method: each node that runs is a line, each value it takes an expression. */
struct FPurrGraphWriter
{
	using FLine = FPurrBlueprints::FLine;

	explicit FPurrGraphWriter(FPurrBlueprints& InOwner) : Owner(InOwner) {}

	/** Head: the method up to its name. Tail: what follows its parameters (` const override`). */
	TArray<FLine> Event(const UEdGraphNode* Node, const FString& Head, const FString& Tail = {});
	/** An event with a Match Command node after it. */
	TArray<FLine> Command(const UK2Node_MatchCommand* Node);
	/** An event with a Match View Call node after it, which this machine runs in Unreal: its declaration alone. */
	TArray<FLine> Shown(const UK2Node_MatchViewCall* Node);
	/** One this machine runs in Unreal: its declaration alone. */
	TArray<FLine> Heard(const UK2Node_MatchEvent* Node, const FString& Head);
	/** Over: the C++ native event it overrides, which C++ names Name_Implementation, or null. */
	TArray<FLine> Function(const UEdGraph* Graph, const UFunction* Over = nullptr);
	/** One state's Enter, Simulate or Exit: what a State Machine node's pin runs, as a method of its own with nothing handed. */
	TArray<FLine> StatePart(const UEdGraphNode* Node, const UEdGraphPin* Exec, const FString& Head);

	/** A type as C++ has it, empty for one simulated code can't hold. */
	static FString TypeName(const FEdGraphPinType& Type);
	/** Enhanced Input's UInputAction, which simulated code reads and the match doesn't hold. */
	static bool IsAction(const FEdGraphPinType& Type);

private:
	using FStops = TArray<const UEdGraphPin*>; // Where an arm of a branch ends, as both come there

	TArray<FLine> Whole(const UEdGraphNode* From, const FString& Head, const TArray<FString>& More = {}, const FString& Tail = {}); // More: parameters after its pins'
	FString Params(const UEdGraphNode* Node);
	void Put(const UEdGraphNode* Node, const FString& Text);
	FString Fail(const UEdGraphNode* Node, const FString& Why);
	FString CantUse(const UEdGraphNode* Node);
	FString Keep(const UEdGraphPin* Pin); // The local that holds what a node gave

	// What runs (PurrGraphWriter.cpp)
	void Run(const UEdGraphPin* Exec, const FStops& Stops);
	void RunBlock(const UEdGraphNode* Node, const UEdGraphPin* Exec, const FStops& Stops);
	void RunCall(const UK2Node_CallFunction* Call);
	void RunTrace(const UK2Node_CallFunction* Call);
	void RunAsked(const UK2Node_CallFunction* Node, const TCHAR* Form);
	FString Asked(const UK2Node_CallFunction* Node);
	bool Chosen(const UEdGraphPin* Channel, FString& Out);
	FString Sized(const UK2Node_CallFunction* Call);
	void RunOpenLevel(const UK2Node_CallFunction* Node, bool bSoft);
	void RunStream(const UK2Node_CallFunction* Node);
	static FString LevelOn(const UEdGraphPin* Level, bool bSoft);
	const UEdGraphPin* RunChoice(const UEdGraphNode* Node, const FString& Test, const UEdGraphPin* Then, const UEdGraphPin* Else, const FStops& Stops);
	const UEdGraphPin* RunMacro(const UEdGraphNode* Node, const FStops& Stops);
	void RunBody(const UEdGraphNode* Node, const UEdGraphPin* Body, const FString& First); // A loop's, whose Break may be wired
	static bool IsBreak(const UEdGraphPin* Pin);
	const UEdGraphPin* RunEach(const UEdGraphNode* Node); // Maps and sets (PurrGraphContainers.cpp)
	FString Looped(const UEdGraphPin* Pin);
	void RunMapOrSet(const UK2Node_CallFunction* Node);
	void RunArray(const UK2Node_CallFunction* Node);
	static bool IsMapOrSet(const UClass* Library);
	static bool CanKey(const FEdGraphPinType& Type);
	static const UEdGraphPin* Next(const UEdGraphPin* Exec); // The pin it comes to, whose node is run
	static TArray<const UEdGraphPin*> Ways(const UEdGraphNode* Node);
	static const UEdGraphPin* Join(TConstArrayView<const UEdGraphPin*> Arms);

	// State machines (PurrGraphMachines.cpp)
	void RunMachine(const UK2Node_StateMachine* Node);
	FString MachineCall(const UK2Node_CallFunction* Node); // Restart State Machine, Ticks In State

	// What a node takes, and what it gives (PurrGraphValues.cpp)
	static const UEdGraphPin* Past(const UEdGraphPin* Pin); // A wire's other end, past the knots on it
	static bool IsExec(const UEdGraphPin* Pin);
	FString In(const UEdGraphNode* Node, FName Pin);
	FString In(const UEdGraphPin* Pin);
	FString Out(const UEdGraphPin* Pin);
	FString Literal(const UEdGraphNode* Node, const FEdGraphPinType& Is, const FString& Said, const UObject* Object, const FString& Called);
	FString Call(const UK2Node_CallFunction* Node);
	static const UEdGraphPin* Given(const UK2Node_CallFunction* Node);
	FString Variable(const UEdGraphNode* Node);
	FString On(const UEdGraphNode* Node);
	FString NameOf(const UClass* Class);

	// Delay (PurrGraphWaits.cpp)
	struct FPart // The event's own method, and one for what's wired to each Delay
	{
		struct FCall { int32 Line; int32 To; };
		TArray<FString> Takes() const; // What it's handed, as it reads it and hasn't it itself

		const UEdGraphNode* Delay = nullptr;
		FString Name;
		TArray<FLine> Lines;
		TArray<FString> Locals;
		TSet<FString> Uses, Own; // Names of what nodes gave
		TArray<FCall> Calls;
		bool bOpen = true;
		bool bTimed = false; // Handed its seconds
	};
	static bool IsDelay(const UEdGraphNode* Node); // ...or a node that ends as one does: IsStream's
	static bool IsStream(const UEdGraphNode* Node);
	static FString TaskOf(const UEdGraphNode* Delay);
	FString Use(const FString& Name, const UEdGraphPin* Pin);
	void RunDelay(const UK2Node_CallFunction* Node);
	TArray<FLine> Finish();

	FPurrBlueprints& Owner;
	TArray<FLine> Lines; // Of the part being written
	TArray<FPart> Methods = { FPart() };
	int32 Current = 0;
	TArray<FString> Locals;
	TArray<FString> Held; // The names of locals that hold what nodes gave
	TMap<FString, FString> Types; // ...and their types, and those of what the event gives
	TMap<const UEdGraphPin*, FString> Kept;
	TArray<const UEdGraphNode*> Running; // To tell a graph that goes back to itself
	TSet<const UEdGraphNode*> Ran;       // Every node this writer has run
	TMap<const UEdGraphNode*, FString> Breaks; // Of the loops whose Break is wired: the local that says one was broken
	int32 Depth = 1;
	int32 Made = 0;
	bool bTangled = false;
	bool bState = false; // Writing a state's part: what the graph gave before the State Machine node isn't here
};
