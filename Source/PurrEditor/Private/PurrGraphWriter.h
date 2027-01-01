#pragma once

#include "K2Node_Event.h"
#include "PurrBlueprints.h"
#include "Simulated.h"

struct FEdGraphPinType;
class UCurveBase;
class UEdGraphPin;
class UK2Node_CallFunction;
class UK2Node_DynamicCast;
class UK2Node_FunctionEntry;
class UK2Node_GetDataTableRow;
class UK2Node_MatchCommand;
class UK2Node_MatchEvent;
class UK2Node_MatchViewCall;
class UK2Node_MultiGate;
class UK2Node_StateMachine;
class UK2Node_TemporaryVariable;
class UK2Node_Timeline;
class UK2Node_VariableGet;
class UTimelineTemplate;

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
	/** What a pin of a State Machine node runs, one state's Enter, Simulate or Exit, or of a Timeline: a method of its own with nothing handed. */
	TArray<FLine> Part(const UEdGraphNode* Node, const UEdGraphPin* Exec, const FString& Head);

	// Timelines (PurrGraphTimelines.cpp)
	static void WriteTimeline(FPurrBlueprints& Owner, const UClass* Class, const UTimelineTemplate* Its);
	static const UTimelineTemplate* TimelineOf(const UK2Node_Timeline* Node);
	static const UEdGraphNode* RunsAgain(const UTimelineTemplate* Its, const UEdGraphPin* From, TSet<const UEdGraphNode*>& Been);
	static const UTimelineTemplate* TimelineGiven(const UEdGraphPin* Target, const UClass*& Class, const UK2Node_VariableGet*& Get);
	static void Walk(const UEdGraphPin* Exec, TSet<const UEdGraphNode*>& Runs, TSet<const UEdGraphPin*>& Reads, const UEdGraphPin* Body = nullptr); // (PurrGraphReads.cpp)

	/** A type as C++ has it, empty for one simulated code can't hold. */
	static FString TypeName(const FEdGraphPinType& Type);
	/** Enhanced Input's UInputAction, which simulated code reads and the match doesn't hold. */
	static bool IsAction(const FEdGraphPinType& Type);
	static bool CanCast(const UClass* Class);
	static constexpr const TCHAR* NoCast = TEXT("A simulated graph casts to the classes of simulated Actors, their simulated components and the project's data assets, to the project's interfaces and to Nav Link Proxy.");
	static const UEdGraphPin* Past(const UEdGraphPin* Pin); // A wire's other end, past the knots on it and the edges of collapsed graphs and macros
	static const UEdGraphNode* Real(const UEdGraphNode* Node); // The one drawn, for one of a macro's copy (PurrGraphTunnels.cpp)
	static void Forget(); // Those copies, once all is written
	static bool IsExec(const UEdGraphPin* Pin);
	static bool IsRun(const UEdGraphNode* Node); // Whether a wire runs it, or it begins one
	static bool IsTimer(const UFunction* Function);
	static inline const TCHAR* const LeftOut = TEXT("PURR_LEFT_OUT;"); // What stands for a node that is lost (compiler/unreal/lower.c)

	/** The structs, enums and interfaces made in the editor that this build's graphs name, as C++, once all of those are written. */
	FString EditorTypes();
	static void ForgetTypes();
	/** That a graph's node sends or hears one as an event, or has it as the player's input. The node says why it can't. */
	void Says(const UEdGraphNode* Node, const UScriptStruct* Struct, bool bInput);
	/** What the match comes to, where it is: Match::Result<FRaceResult>(). */
	FString Result(const class UK2Node_MatchResult* Node);

	// Interfaces (PurrGraphInterfaces.cpp)
	static const UClass* FaceOf(const UFunction* Function); // The interface whose function this is, or whose a Blueprint's own is, null for none
	static bool DoesChange(const UFunction* Function, FName Name); // What its input is given (PurrGraphReferences.cpp)
	static bool IsFace(const UClass* Class);                // One made in the editor, or the project's C++
	static FString NameOfFace(const UClass* Face, const TCHAR* First = TEXT("I"));
	/** A function as C++ declares it: what it returns, Empty that type's default, and each it takes. False where it takes what the match can't, which Why then says. */
	static bool Signature(const UFunction* Of, FString& Gives, TArray<FString>& Takes, FString* Why = nullptr, FString* Empty = nullptr);

private:
	static inline const FName WorldContext = TEXT("__WorldContext"); // The parameter Unreal gives each function of a Blueprint library
	using FStops = TArray<const UEdGraphPin*>; // Where an arm of a branch ends, as both come there

	TArray<FLine> Whole(const UEdGraphNode* From, const FString& Head, const TArray<FString>& More = {}, const FString& Tail = {}); // More: parameters after its pins'
	FString Params(const UEdGraphNode* Node);
	void AddLocals(const UK2Node_FunctionEntry* Entry);
	void Put(const UEdGraphNode* Node, const FString& Text);
	// No node is lost, nor a wire that runs one: a node the match runs ends as C++, as an error on it, or as nothing for a reason
	// said where it's run, and a wire is followed to what's written of the node it comes to. One that ends as none of them is
	// written as a line `purr` stops the build at, on its node
	void Because(const UEdGraphNode* Node, const FString& Why);
	void Lost(const UEdGraphNode* Node);
	void Missed(const UEdGraphPin* Exec);
	FString Fail(const UEdGraphNode* Node, const FString& Why);
	FString CantUse(const UEdGraphNode* Node);
	FString Keep(const UEdGraphPin* Pin); // The local that holds what a node gave, or the field where others read it

	// What a node gave, for a part of the graph that didn't run it (PurrGraphReads.cpp)
	void Begin(const UEdGraphNode* Node);
	FString Before(const UEdGraphPin* Pin);
	FString Stored(const UEdGraphPin* Pin, const FString& Type);
	FString KeptType(const UEdGraphPin* Pin);

	FString Timeline(const UClass* Class, const UTimelineTemplate* Its, const UEdGraphNode* By);
	void RunTimeline(const UK2Node_Timeline* Node, const UEdGraphPin* By);
	FString TimelineOut(const UK2Node_Timeline* Node, const UEdGraphPin* Pin);
	FString TimelineCall(const UK2Node_CallFunction* Node);
	FString CurveNamed(const UCurveBase& Curve);

	// What runs (PurrGraphWriter.cpp)
	void Run(const UEdGraphPin* Exec, const FStops& Stops);
	void RunBlock(const UEdGraphNode* Node, const UEdGraphPin* Exec, const FStops& Stops);
	void RunCall(const UK2Node_CallFunction* Call);
	void RunTrace(const UK2Node_CallFunction* Call);
	FString PassedBy(const UK2Node_CallFunction* Call);
	void RunAsked(const UK2Node_CallFunction* Node, const TCHAR* Form);
	FString Asked(const UK2Node_CallFunction* Node);
	bool Chosen(const UEdGraphPin* Channel, FString& Out);
	FString Sized(const UK2Node_CallFunction* Call);
	void RunOpenLevel(const UK2Node_CallFunction* Node, bool bSoft);
	void RunFind(const UK2Node_CallFunction* Node); // Get All Actors of Class and its like
	void RunStream(const UK2Node_CallFunction* Node);
	static FString LevelOn(const UEdGraphPin* Level, bool bSoft);
	const UEdGraphPin* RunChoice(const UEdGraphNode* Node, const FString& Test, const UEdGraphPin* Then, const UEdGraphPin* Else, const FStops& Stops);
	const UEdGraphPin* RunMacro(const UEdGraphNode* Node, const FStops& Stops);
	void RunBody(const UEdGraphNode* Node, const UEdGraphPin* Body, const FString& First); // A loop's, whose Break may be wired
	static bool IsBreak(const UEdGraphPin* Pin);
	const UEdGraphPin* RunEach(const UEdGraphNode* Node); // Maps and sets (PurrGraphContainers.cpp)
	const UEdGraphPin* RunEntries(const class UK2Node_ForEachElementInEnum* Node); // An enum's
	static const TCHAR* const EachTime; // Why a loop can't read what it's wired to
	static bool IsLoop(const UEdGraphNode* Node);
	static bool GoesThrough(const UEdGraphNode* Node, const UEdGraphPin*& Array, const UEdGraphPin*& Item, const UEdGraphPin*& Index); // An array, one way or the other
	bool ReadAfter(const UEdGraphPin* Body, TConstArrayView<const UEdGraphPin*> Any) const; // Whether what isn't in this loop's body reads one of these
	void KeepRound(const UEdGraphPin* Gives, const FString& Name, bool bAfter); // Name: a local of the loop's own, or bAfter, one there after it too
	FString Looped(const UEdGraphNode* Node, const UEdGraphPin* Gives);      // What a loop gave, once its body is over
	FString Looped(const UEdGraphPin* Pin);
	void RunMapOrSet(const UK2Node_CallFunction* Node);
	void RunArray(const UK2Node_CallFunction* Node);
	FString MostOf(const UK2Node_CallFunction* Node, const UEdGraphPin* Pin); // Max of Int Array and its like, which give two things
	static bool IsMapOrSet(const UClass* Library);
	static bool CanKey(const FEdGraphPinType& Type);
	static const UEdGraphPin* Next(const UEdGraphPin* Exec); // The pin it comes to, whose node is run
	const UEdGraphPin* Follow(const UEdGraphPin* Exec);      // ...by what is about to write that node, now or where a branch's arms meet
	static TArray<const UEdGraphPin*> Ways(const UEdGraphNode* Node);
	static const UEdGraphPin* Join(TConstArrayView<const UEdGraphPin*> Arms);

	// Collapsed graphs, macros and what they remember (PurrGraphTunnels.cpp)
	static const UEdGraphPin* Through(const UEdGraphPin* Pin);
	static FName StandardMacro(const UEdGraphNode* Node); // One of Unreal's this writer has a form for, like For Loop
	static FString Named(const UEdGraphNode* Node);
	static bool InEvents(const UEdGraphNode* Node); // ...and not in a function
	FString Remembered(const UEdGraphNode* Node, const FString& What, const FString& Type);
	FString Temporary(const UK2Node_TemporaryVariable* Node);
	const UEdGraphPin* RunGate(const UK2Node_MultiGate* Node, const UEdGraphPin* By, const FStops& Stops);

	// What's given by reference (PurrGraphReferences.cpp)
	static bool Changes(const FEdGraphPinType& Is);
	static bool Changes(const UEdGraphPin* Pin, bool bDoes = false);
	static bool IsChanged(const UEdGraphPin* Input, bool bDoes = false);
	static const UFunction* Declared(const UFunction* Function);
	static bool ByReference(const UFunction* Function, FName Name);
	static bool IsCopy(const UEdGraphPin* Pin);
	FString Place(const UEdGraphPin* Pin);

	// Data Tables (PurrGraphTables.cpp)
	const UEdGraphPin* RunRow(const UK2Node_GetDataTableRow* Node, const FStops& Stops);
	FString TableCall(const UK2Node_CallFunction* Node);
	/** A Physics Constraint's (PurrGraphConstraints.cpp), and the Actor that one of its two components is of. */
	FString ConstraintCall(const UK2Node_CallFunction* Node);
	FString Holder(const UK2Node_CallFunction* Node, const UEdGraphPin* Pin);

	// State machines (PurrGraphMachines.cpp)
	void RunMachine(const UK2Node_StateMachine* Node);
	FString MachineCall(const UK2Node_CallFunction* Node); // Restart State Machine, Ticks In State

	// Timers (PurrGraphTimers.cpp)
	struct FTimed // What one calls, and the handle a Blueprint knows it by
	{
		FString Object, On, Method, Handle; // On: `(Gun)->`, nothing for this Actor
		const UClass* Holds = nullptr;      // The Blueprint that has the handle, null for none
	};
	bool TimerEvent(const UK2Node_CallFunction* Node, FTimed& Is);
	FString TimerHandle(const UK2Node_CallFunction* Node, const FTimed& Timed);
	void RunTimer(const UK2Node_CallFunction* Node);
	FString TimerCall(const UK2Node_CallFunction* Node);

	// What a node takes, and what it gives (PurrGraphValues.cpp)
	FString In(const UEdGraphNode* Node, FName Pin);
	FString In(const UEdGraphPin* Pin);
	FString Out(const UEdGraphPin* Pin);
	FString Literal(const UEdGraphNode* Node, const FEdGraphPinType& Is, const FString& Said, const UObject* Object, const FString& Called);
	FString Moves(const UK2Node_CallFunction* Node);
	FString Call(const UK2Node_CallFunction* Node);
	FString FaceCall(const UK2Node_CallFunction* Node, const UClass* Face);
	FString Casts(const UK2Node_DynamicCast* Node);
	static void DrawnFaces(TMap<FString, FString>& All);
	static void ForgetFaces();
	TArray<FString> Handed(const UK2Node_CallFunction* Node, const UFunction* Function);
	static FString Wrapped(const FString& Value); // `(Value)`, where it isn't a name
	static FString Nothing(const FEdGraphPinType& Type); // What one of a type starts with, empty for what a graph has no word for
	static const UEdGraphPin* Given(const UK2Node_CallFunction* Node);
	static FString Entry(FString Type, const FString& Name); // An enum's
	static bool IsProjects(const UFunction* Function); // Written by the project, and the match runs it as it runs its own
	FString Variable(const UEdGraphNode* Node);
	FString On(const UEdGraphNode* Node);
	FString NameOf(const UClass* Class);

	// Structs, and what is made in the editor (PurrGraphStructs.cpp)
	static FString NameOf(const UScriptStruct& Struct);
	static FString NameOf(const UEnum& Enum);
	static FString Named(const UEnum& Enum, const FString& Is, bool bName);
	FString Member(const UEdGraphNode* Node, const UScriptStruct* Struct, const FString& Name);
	FString Make(const UEdGraphNode* Node, const UScriptStruct& Struct, TConstArrayView<UEdGraphPin*> Pins, const FString& Before = {});
	FString Value(const UEdGraphNode* Node, const FProperty& Property, const void* At, const FString& Called);
	FString Filled(const UEdGraphNode* Node, const UScriptStruct& Struct, const void* At, const FString& Called);
	FString Imported(const UEdGraphNode* Node, const UScriptStruct& Struct, const FString& Said, const FString& Called);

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
	const UEdGraphPin* Root = nullptr;   // Where what's written begins
	TArray<const UEdGraphNode*> Running; // To tell a graph that goes back to itself
	TSet<const UEdGraphNode*> Ran;       // Every node this writer has run
	TSet<const UEdGraphNode*> Told;      // ...and those that ended as they must, the last time each was
	TMap<const UEdGraphPin*, TArray<const UEdGraphPin*>> Coming; // By the pin they come to, the wires followed whose node is yet to be written
	TSet<const UEdGraphPin*> Followed;   // ...and those whose node was
	TMap<const UEdGraphNode*, FString> Breaks; // Of the loops whose Break is wired: the local that says one was broken
	int32 Depth = 1;
	int32 Made = 0;
	bool bTangled = false;
	const UFunction* Overrides = nullptr; // What the function being written is C++'s or an interface's
	FString Unreached; // What the function being written returns where a path comes to no Return Node, nothing for one that returns nothing
	const TCHAR* Me = TEXT("this"); // This Actor, which a function library's function hasn't
	bool bApart = false; // Writing what a pin of a State Machine node or a Timeline runs: what the graph gave before isn't here
};
