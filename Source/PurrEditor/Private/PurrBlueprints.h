#pragma once

#include "CoreMinimal.h"

class UBlueprint;
class UEdGraph;
class UEdGraphNode;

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

private:
	friend struct FPurrGraphWriter;

	struct FLine
	{
		FString Text;
		TWeakObjectPtr<const UEdGraphNode> Node;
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
	};
	struct FNeeded
	{
		const UClass* Class;
		FName Function;
		const UEdGraphNode* By;
	};
	using FNodes = TArray<TWeakObjectPtr<const UEdGraphNode>>;

	void Add(const UClass* Class); // A Blueprint's, to be written
	void Need(const UClass* Class, FName Function, const UEdGraphNode* By);
	void AddParts(const UClass* Class); // Its simulated components' classes
	void AddHeld(const UStruct* Type, const void* In); // Every Blueprint its properties name
	void WriteEvents(const UClass* Class);
	void WriteHeard(const UClass* Class); // Its Match Event and Match Command nodes
	void WriteOverrides(const UClass* Class); // Its graphs that override a C++ UFUNCTION(BlueprintNativeEvent)
	void WriteFunction(const FNeeded& Needed);
	FString NextWait(const UEdGraphNode* Delay, const FString& Task); // What ends the name of one more method of what comes after it
	FString Text(const FWritten& Class, FNodes& Nodes) const;
	void Fail(const UEdGraphNode* Node, const FString& Why) const;
	static void SayOf(const UEdGraphNode* Node, const FString& Why, bool bError);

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
