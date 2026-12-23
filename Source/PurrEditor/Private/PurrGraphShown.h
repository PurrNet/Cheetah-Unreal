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
	};

	void Go();
	void Then(const UEdGraphNode* Node);
	void Look(const UEdGraphNode* Node);
	void Sets(const UEdGraphNode* Node, const UK2Node_Variable* Of);
	void Calls(const UClass* Class, FName Name, const FString& On, const UEdGraphNode* By);
	void Put(const UEdGraphNode* Node, const FString& Line, const FString& Why);
	bool On(const UEdGraphNode* Node, FString& Before, FString& Is);
	bool Variable(const UK2Node_Variable* Node, FString& Before, FString& Is);
	FString Ends(const TCHAR* Do) const;
	static const UK2Node_VariableGet* Given(const UEdGraphPin* Pin);

	FPurrBlueprints& Owner;
	FPlace At;
	TArray<FPlace> Left;
	TSet<const UEdGraphNode*> Seen;
	TMap<const UClass*, TArray<FPurrBlueprints::FLine>> Lines;
	int32 Made = 0;
};
