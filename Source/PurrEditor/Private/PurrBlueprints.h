#pragma once

#include "CoreMinimal.h"
#include "UObject/StrongObjectPtr.h"

class UBlueprint;
class UCurveBase;
class UEdGraph;
class UEdGraphNode;
class UEdGraphPin;
class UK2Node_Event;
class UTimelineTemplate;
struct FPurrSaid;

/**
 * The simulated graphs of Blueprints, written as the simulated C++ they mean, for `purr unreal` to read beside the
 * project's own (compiler/unreal). A graph is simulated where it begins at a simulated event, or is a function one of
 * those calls. What can't be the match's is an error on its node.
 */
class FPurrBlueprints
{
public:
	/** Writes the Blueprints that levels and the classes they may spawn need. False where one has an error, which the Output Log then says. */
	bool Write(TConstArrayView<UWorld*> Levels, const FString& Folder);

	/** Whether what it wrote has each Blueprint that a level's Actors are of or name. */
	bool Knows(UWorld* Level) const;

	/** Whether there was any. */
	bool HasAny() const { return Written.Num() > 0; }

	/** The curves its graphs name, for the level's text to have the rows of. */
	TConstArrayView<TStrongObjectPtr<const UCurveBase>> NamedCurves() const { return Curves; }

	/** Where what purr said is of a line written here: says it of that line's node, and is true. */
	bool Say(const FPurrSaid& Said) const;
	/** The interface's own function that a class's of this name is, null for none. */
	static const UFunction* FaceEvent(const UClass* Class, FName Name);
	/** What a Blueprint's function or event of this name overrides, as Name_Implementation: C++'s UFUNCTION(BlueprintNativeEvent), or an interface's. */
	static const UFunction* Overridden(const UClass* Class, FName Name);
	/** Whether a graph may call the parent's: the match runs those of SimulatedTick and its like by itself. */
	static bool MayCallParent(const UClass* Parent, FName Name);
	/** Whether it's a Blueprint Function Library, whose functions are static ones of a class of its own, as C++'s are. */
	static bool IsLibrary(const UClass* Class);
	/** Says it of a node, in its Blueprint too. */
	static void SayOf(const UEdGraphNode* Node, const FString& Why, bool bError);
	/** The node a line was last written of, by the file's name. Null where it was none's, or this editor didn't write it. */
	static const UEdGraphNode* NodeAt(const FString& File, int32 Line);

private:
	friend struct FPurrGraphWriter;
	friend struct FPurrShownGraphs;

	struct FLine
	{
		FString Text;
		TWeakObjectPtr<const UEdGraphNode> Node;
		FString Why; // What purr refuses it for, in a graph's words, where its own are C++'s (PurrGraphShown.cpp)
	};
	struct FMethod
	{
		FName Name;
		TArray<FLine> Lines;
	};
	struct FRemembered // A field that no variable of the Blueprint's is, and the node it's for
	{
		FString Type;
		TWeakObjectPtr<const UEdGraphNode> Node;
	};
	struct FTimeline // One the match has: the method that plays it, and which of its lines is that one's head
	{
		const UTimelineTemplate* Its;
		FString Tick;
		int32 Method, Line;
	};
	struct FWritten
	{
		UBlueprint* Blueprint = nullptr;
		TArray<FMethod> Methods;
		TMap<FString, int32> Waits; // Each Delay's task, and how many methods go on after it
		TSet<FString> Timers;       // The handles of those a node knows by what they call (PurrGraphTimers.cpp)
		TMap<FString, FRemembered> Remembers; // What macros, MultiGates and others keep from one time to the next (PurrGraphTunnels.cpp)
		TArray<FTimeline> Timelines;
	};
	struct FNeeded
	{
		const UClass* Class;
		FName Function;
		const UEdGraphNode* By;
	};
	struct FFrom // What a line was written of
	{
		TWeakObjectPtr<const UEdGraphNode> Node;
		FString Why;
	};
	using FNodes = TArray<FFrom>;
	enum class ERuns { Match, Machine, Sent }; // Sent: a command, which a call asks of the match

	void Add(const UClass* Class); // A Blueprint's, to be written
	void AddPlaced(UWorld* Level); // ...those of a level's Actors
	void Need(const UClass* Class, FName Function, const UEdGraphNode* By);
	void NeedFace(const UClass* Face, FName Function) { Faces.Add({ Face, Function }); } // An interface's, of whatever class has it
	bool NeedOverrides(); // What else answers one the match calls. False for no more
	void MarkOverrides(); // `virtual` and `override`, once all are written
	bool Has(const UClass* Class, FName Function) const; // A Blueprint's own function or event of that name, with something wired to it
	static const UEdGraphNode* EntryOf(const UClass* Class, FName Function); // Where that begins, null for none
	ERuns WhoRuns(const UClass* Class, const UEdGraphNode* Event) const; // Known once each simulated graph is written
	void AddTimer(const UClass* Class, const FString& Handle) { Classes[Class].Timers.Add(Handle); }
	void AddParts(const UClass* Class); // Its simulated components' classes
	void AddHeld(const UStruct* Type, const void* In); // Every Blueprint its properties name
	void AddAssets(const UStruct* Type); // ...and what the project's data assets of the classes it may name are, and name
	void AddAssets(const FProperty* Property);
	void AddTables(); // ...its Data Tables' rows too, where the match may read one
	void AddRows(const UScriptStruct& Row);
	void WriteEvents(const UClass* Class);
	void WriteHeard(const UClass* Class); // Its Match Event and Match Command nodes
	void WriteOverrides(const UClass* Class); // Its graphs that override a C++ UFUNCTION(BlueprintNativeEvent)
	void WriteFunction(const FNeeded& Needed);
	static bool MayRun(const UClass* Class, const UEdGraphNode* Event); // Whether the match may, as far as its node says
	void FindReads(const UClass* Class);
	void NeedTimeline(const UClass* Class, const UTimelineTemplate* Its, const UEdGraphNode* By);
	void OrderTimelines(const UClass* Class, FWritten& Written) const;
	FString NextWait(const UEdGraphNode* Delay, const FString& Task); // What ends the name of one more method of what comes after it
	FString Text(const FWritten& Class, FNodes& Nodes) const;
	void Fail(const UEdGraphNode* Node, const FString& Why) const;

	TMap<const UClass*, FWritten> Classes;
	TSet<const UStruct*> Families;    // The data assets' looked through, and the tables' rows
	TArray<const UClass*> Left;       // Whose events aren't written yet
	TArray<FNeeded> Functions;        // ...and functions
	TSet<TPair<const UClass*, FName>> Faces; // Of the interfaces, those graphs call
	TSet<TPair<const UClass*, FName>> Known;
	TMap<FString, FNodes> Written;    // By file: each line's node
	FString Place;                    // The folder they're in, whole
	TSet<const UEdGraphNode*> Machines; // State Machine nodes written, once each
	TArray<const UEdGraphNode*> InMachines; // ...those whose state's pin is being written now
	TSet<const UTimelineTemplate*> Timelines; // Those the match has (PurrGraphTimelines.cpp)
	TArray<TPair<const UClass*, const UTimelineTemplate*>> Playing; // ...and which aren't written yet
	TSet<const UTimelineTemplate*> Played; // ...and which something of the match's plays, or puts at a time
	TMap<const UTimelineTemplate*, const UEdGraphNode*> TracksRead; // ...or reads a track of
	TArray<TStrongObjectPtr<const UCurveBase>> Curves;
	// Pins that a part of an event graph reads and another runs: known before any is written, stored as a node gives them, and
	// read (PurrGraphReads.cpp). Ran: every node the match runs
	TSet<const UEdGraphPin*> Reads, Gave, Wants;
	TSet<const UEdGraphNode*> Ran;
	TArray<TPair<const UEdGraphNode*, const UEdGraphNode*>> MachineCalls; // A Restart or Ticks In State node, and its machine
	mutable bool bFailed = false;
};
