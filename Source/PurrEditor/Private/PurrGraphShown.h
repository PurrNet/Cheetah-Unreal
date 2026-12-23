#pragma once

#include "PurrBlueprints.h"

class UEdGraphPin;
class UK2Node_Variable;
class UK2Node_VariableGet;

/** What the graphs this machine runs touch of the match's, for purr to refuse as it does in C++. */
struct FPurrShownGraphs
{
	explicit FPurrShownGraphs(FPurrBlueprints& InOwner) : Owner(InOwner) {}

	/** Of every Blueprint that's written, once what the match runs of them all is known. */
	void Write();

private:
	struct FPlace
	{
		const UClass* Class = nullptr;
		const UEdGraphNode* Node = nullptr;
		FString Event; // What runs it, as its graph shows it
		bool bBegins = false; // Begin Play, which On Spawned is the match's of
		FString Plays;        // The Timeline of this machine's whose pin runs it, by its name
		bool bAuto = false;   // ...which plays by itself (AutoPlay)
	};

	void Go();
	void Then(const UEdGraphNode* Node);
	void Look(const UEdGraphNode* Node);
	void Asks(const UEdGraphNode* From);
	void Told(const UEdGraphNode* Node, const UTimelineTemplate* Its);
	void Sets(const UEdGraphNode* Node, const UK2Node_Variable* Of);
	void Calls(const UClass* Class, FName Name, const FString& On, const UEdGraphNode* By);
	void CallsFace(const UClass* Face, FName Name, const UEdGraphNode* By);
	void PutCall(const UEdGraphNode* By, const FString& On, FName Name);
	FPurrBlueprints::ERuns WhoRuns(const UClass* Class, FName Name, const UEdGraphNode* In) const;
	void Put(const UEdGraphNode* Node, const FString& Line, const FString& Why);
	bool On(const UEdGraphNode* Node, FString& Before, FString& Is);
	bool Variable(const UK2Node_Variable* Node, FString& Before, FString& Is);
	FString Ends(const TCHAR* Do) const;
	static const UK2Node_VariableGet* Given(const UEdGraphPin* Pin);

	FPurrBlueprints& Owner;
	FPlace At;
	TArray<FPlace> Left;
	TSet<const UEdGraphNode*> Seen;
	TSet<const UEdGraphNode*> Does; // What this machine runs of the event graphs
	TMap<const UEdGraphPin*, FString> Read; // ...the pins of others those read, and what runs what reads each
	TMap<const UClass*, TArray<FPurrBlueprints::FLine>> Lines;
	int32 Made = 0;
};
