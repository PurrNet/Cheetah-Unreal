#pragma once

#include "CoreMinimal.h"

class UBlueprint;
class UEdGraph;
class UEdGraphNode;
class UK2Node_Event;

/**
 * The simulated graphs of Blueprints, written as the simulated C++ they mean, for `purr unreal` to read beside the
 * project's own (compiler/unreal). A graph is simulated where it begins at a simulated event, or is a function one of
 * those calls. What can't be the match's is an error on its node.
 */
class FPurrBlueprints
{
public:
	/** Writes the Blueprints a level and the classes it may spawn need. False where one has an error, which the Output Log then says. */
	bool Write(UWorld* Level, const FString& Folder);

	/** Whether there was any. */
	bool HasAny() const { return Written.Num() > 0; }

	/** Where what purr said is of a line written here: says it of that line's node, and is true. */
	bool Say(const FString& Whole) const;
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
	struct FWritten
	{
		UBlueprint* Blueprint = nullptr;
		TArray<FMethod> Methods;
		TMap<FString, int32> Waits; // Each Delay's task, and how many methods go on after it
		TSet<FString> Timers;       // The handles of those a node knows by what they call (PurrGraphTimers.cpp)
		TMap<FString, FString> Remembers; // What macros and MultiGates keep from one time to the next, and its type (PurrGraphTunnels.cpp)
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
	void Need(const UClass* Class, FName Function, const UEdGraphNode* By);
	bool Has(const UClass* Class, FName Function) const; // A Blueprint's own function or event of that name, with something wired to it
	static const UEdGraphNode* EntryOf(const UClass* Class, FName Function); // Where that begins, null for none
	ERuns WhoRuns(const UClass* Class, const UEdGraphNode* Event) const; // Known once each simulated graph is written
	void AddTimer(const UClass* Class, const FString& Handle) { Classes[Class].Timers.Add(Handle); }
	void AddParts(const UClass* Class); // Its simulated components' classes
	void AddHeld(const UStruct* Type, const void* In); // Every Blueprint its properties name
	void WriteEvents(const UClass* Class);
	void WriteHeard(const UClass* Class); // Its Match Event and Match Command nodes
	void WriteOverrides(const UClass* Class); // Its graphs that override a C++ UFUNCTION(BlueprintNativeEvent)
	void WriteFunction(const FNeeded& Needed);
	FString NextWait(const UEdGraphNode* Delay, const FString& Task); // What ends the name of one more method of what comes after it
	FString Text(const FWritten& Class, FNodes& Nodes) const;
	void Fail(const UEdGraphNode* Node, const FString& Why) const;

	TMap<const UClass*, FWritten> Classes;
	TArray<const UClass*> Left;       // Whose events aren't written yet
	TArray<FNeeded> Functions;        // ...and functions
	TSet<TPair<const UClass*, FName>> Known;
	TMap<FString, FNodes> Written;    // By file: each line's node
	TSet<const UEdGraphNode*> Machines; // State Machine nodes written, once each
	TArray<const UEdGraphNode*> InMachines; // ...those whose state's pin is being written now
	TArray<TPair<const UEdGraphNode*, const UEdGraphNode*>> MachineCalls; // A Restart or Ticks In State node, and its machine
	mutable bool bFailed = false;
};
