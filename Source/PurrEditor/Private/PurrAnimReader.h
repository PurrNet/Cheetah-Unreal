#pragma once

#include "CoreMinimal.h"
#include "PurrAnimGraph.h"

enum class EAlphaBlendOption : uint8;
class UAnimGraphNode_Base;
class UAnimGraphNode_StateMachineBase;
class UAnimStateNode;
class UAnimStateNodeBase;
class UAnimStateTransitionNode;
class UAnimationAsset;
class UBlendSpace;
class UCurveFloat;
class UEdGraph;
class UEdGraphPin;
struct FAnimNotifyEvent;
struct FPerBoneBlendWeight;

/** Reads an Animation Blueprint's graphs into an FPurrAnimGraph. What it can't is an error on its node, with what to do. */
class FPurrAnimReader
{
public:
	FPurrAnimReader(const UAnimBlueprint* Blueprint, const USkeletalMesh* Mesh, FPurrAnimGraph& Into);
	bool Read(const FTransform& OnActor);

private:
	using FClause = FPurrAnimGraph::FClause;
	using FClauses = TArray<FClause>; // Any of them. None is never, and an empty one always

	// What a graph has where the match takes a number: a variable, how far a state has played, or the number
	struct FValue
	{
		FPurrAnimGraph::EMeasure Of = FPurrAnimGraph::EMeasure::Parameter;
		int32 Parameter = INDEX_NONE;
		double Is = 0;
		bool bFailed = false; // ...which was said
		bool IsNumber() const { return Of == FPurrAnimGraph::EMeasure::Parameter && Parameter == INDEX_NONE; }
		bool Varies() const { return !IsNumber(); }
	};
	// How a state plays its motion
	struct FTiming
	{
		double Speed = 1, Start = 0, TimeScale = 1;
		int32 SpeedParameter = INDEX_NONE, TimeParameter = INDEX_NONE;
		int32 Group = INDEX_NONE; // Its sync group
		FPurrAnimGraph::ELeads Leads = FPurrAnimGraph::ELeads::ByWeight;
		bool bJoinsLate = false;
		FPurrAnimGraph::EWay Way = FPurrAnimGraph::EWay::Straight; // ...to an evaluator's time
		double StartsFrom = -1;
		bool bWaits = false; // ...and where that time was as it was left, once it was
	};
	// The sync markers sequences are matched by, in a loop's order, and how far through the round each is. A round is as many
	// Turns of the loop with the most markers as it takes until all of them are at their first again together
	struct FRound
	{
		TArray<FName> Names;
		TArray<double> At;
		int32 Turns = 1;
		bool bLoop = true;
		bool operator==(const FRound& Other) const { return Names == Other.Names && At == Other.At && bLoop == Other.bLoop; }
	};
	struct FGroup
	{
		FName Name;
		FRound Round;
	};
	// How much of a pose goes over another: a number, a variable, or a bool that fades it in and out
	struct FAlpha
	{
		FValue Is;
		const UAnimGraphNode_Base* Fades = nullptr; // The node whose bool it is
		bool Varies() const { return !Is.IsNumber(); }
	};
	struct FWay // One of the poses a node chooses between
	{
		FString Name;
		const UEdGraphPin* Pose = nullptr;
		FClause When;
		double Duration = 0;
	};

	// PurrAnimRules.cpp: variables, numbers and rules
	void AddParameters();
	void Fail(const UEdGraphNode* Node, const FString& Why);
	void Warn(const UEdGraphNode* Node, const FString& Why) const;
	bool Path(const UEdGraphPin* From, TArray<FString>& Into) const; // A variable's, or a member's of one
	FValue Named(TConstArrayView<FString> Path, const UEdGraphNode* At);
	FValue Operand(const UEdGraphPin* In);
	FValue Literal(const UEdGraphPin* In);
	FValue Value(const UAnimGraphNode_Base* Node, const FString& Name); // One of its settings: its pin's, what's bound to it, or its own
	int32 AsParameter(const FValue& Is); // A number too: one of a graph's own
	FClauses Ask(const UEdGraphPin* In, bool bWanted);
	FClauses Compare(const UEdGraphPin* A, const UEdGraphPin* B, FPurrAnimGraph::EMode Mode);
	FClauses Holds(FValue A, FValue B, FPurrAnimGraph::EMode Mode, const UEdGraphNode* At);
	FClauses RuleIn(const UEdGraph* Graph);
	FClauses And(const FClauses& A, const FClauses& B, const UEdGraphNode* At);
	bool Unasked(const UAnimStateNodeBase* State) const;
	FValue Measured(const UEdGraphNode* Getter);
	int32 Ease(EAlphaBlendOption By, const UCurveFloat* Custom);

	// PurrAnimSync.cpp: what's kept in step
	void ReadGroups();
	void GroupOf(const UAnimGraphNode_Base* Node, FTiming& How) const;
	bool LedBy(const TArray<FPurrAnimGraph::FChild>& Children) const;
	bool HasLoop(const UAnimGraphNode_Base* Node);
	const FRound* RoundFor(const UAnimGraphNode_Base* Node, const FTiming& How, const UAnimSequenceBase* Of, bool bLoop);
	static FRound RoundOf(const TArray<const UAnimSequenceBase*>& All, bool bLoop, bool bAlike);
	static TArray<FVector2D> MarksOf(const UAnimSequenceBase* Of, const FRound& Round);

	// PurrAnimGraph.cpp: poses
	const UAnimGraphNode_Base* Peel(const UEdGraphPin* Pose, bool bSays, bool* bCached = nullptr); // What makes it, past the nodes the match has no part in
	const UEdGraphPin* InputOf(const UAnimGraphNode_Base* Node, const TCHAR* Name) const;
	void Stack(const UEdGraphPin* Pose, const UAnimGraphNode_Base* Below);
	void Blend(const UEdGraphPin* Pose, const UAnimGraphNode_Base* Below, const TArray<float>& Mask, const FAlpha& Weight, bool bOnMesh, const UEdGraphNode* At);
	void Add(const UAnimGraphNode_Base* Differences, FPurrAnimGraph::EBlending Blending, const UAnimGraphNode_Base* By);
	void Weigh(int32 First, const TArray<float>& Mask, const FAlpha& Weight, const UEdGraphNode* At);
	bool IsBlankSomewhere(int32 Machine) const; // Whether a state of it shows what's under its layer
	void Source(const UAnimGraphNode_Base* Node, const UAnimGraphNode_Base* Below);
	const UEdGraphPin* PoseUnder(const UAnimGraphNode_Base* Machine, const UAnimGraphNode_Base* Below); // That its states show, or put differences on
	int32 AddLayer(const FString& Name);
	void AddBase(); // The reference pose, where nothing is under what goes over it
	int32 AddState(int32 Machine, const FString& Name, const FString& On, int32 Motion, const FTiming& How);
	void Gate(int32 Layer, const FAlpha& When);
	void Keep(const FPurrAnimGraph::FPlace& Place, const UAnimGraphNode_Base* Node, bool bResets);
	void Wait(const UAnimGraphNode_Base* Node, int32 Under, int32 Over, bool bVaries);
	FAlpha AlphaOf(const UAnimGraphNode_Base* Node);
	FPurrAnimGraph::FPlace Fill(int32 Machine, const FString& Name, const FString& On, const UEdGraphPin* Pose, const UAnimGraphNode_Base* Below, const UEdGraphNode* At);
	void FillMachine(int32 Machine, const UAnimGraphNode_Base* Node, const FString& On, const UAnimGraphNode_Base* Below);
	void FillStates(int32 Machine, const UAnimGraphNode_StateMachineBase* Node, const FString& On, const UAnimGraphNode_Base* Below);
	void FillWays(int32 Machine, const UAnimGraphNode_Base* Node, const FString& On, const UAnimGraphNode_Base* Below);
	bool WaysOf(const UAnimGraphNode_Base* Node, TArray<FWay>& Out);
	static bool IsMachine(const UAnimGraphNode_Base* Node);
	void Follow(const UAnimStateTransitionNode* By, const UAnimStateNodeBase* From, const FClauses& So, TSet<const UObject*>& Seen, TArray<FPurrAnimGraph::FTransition>& Out);
	FClauses RuleOf(const UAnimStateTransitionNode* By, const UAnimStateNodeBase* From);
	void Leave(const FPurrAnimGraph::FPlace& From, const TArray<FPurrAnimGraph::FTransition>& By); // Before its own ways out
	void Begin(int32 Machine, const FPurrAnimGraph::FPlace& At, const TArray<FPurrAnimGraph::FTransition>& Out, bool bSkips);
	int32 Motion(const UAnimGraphNode_Base* Node, FTiming& How);
	int32 Child(const UAnimGraphNode_Base* Parent, const UEdGraphPin* Pose, FPurrAnimGraph::FChild& Into, FTiming& Parents);
	int32 BlendMotion(const UAnimGraphNode_Base* Node, FTiming& How);
	int32 ClipMotion(const UAnimSequenceBase* Of, bool bLoop, const UEdGraphNode* At, int32 Frame = INDEX_NONE, const FRound* Round = nullptr);
	int32 RestMotion();
	const UAnimationAsset* AssetOf(const UAnimGraphNode_Base* Node, const TCHAR* Setting);
	FString NameOf(const UAnimGraphNode_Base* Node);
	FString Unique(const FString& Name) const;
	TArray<float> SharesOf(const TArray<FPerBoneBlendWeight>& Weights, int32 Index) const;
	int32 Rated(int32 Motion, double Rate); // One at another rate, inside what times it
	void AddBones(const FTransform& OnActor);
	void Hear(const FPurrAnimGraph::FPlace& Place, const FAnimNotifyEvent& Event, bool bEntered, const UEdGraphNode* Node);
	void Unsent(const FAnimNotifyEvent& Event, const UEdGraphNode* Node);
	void SayPassed();
	void SayIgnored();

	const UAnimBlueprint* Blueprint; // Whose variables they are
	const UAnimBlueprint* Drawn = nullptr; // ...and whose graphs, it or a parent of it
	const USkeletalMesh* Mesh;
	FPurrAnimGraph& Into;
	bool bRead = true;
	bool bAdds = false;           // What's read now is differences
	bool bInState = false;        // ...or a state's, where nothing goes over it but differences
	bool bParts = false;          // ...or goes over another pose by a part
	TArray<float> Within;         // The part of the whole pose each bone of what's read now is
	TMap<const UAnimGraphNode_Base*, int32> LayerOf; // Which plays a node already
	TMap<const UAnimGraphNode_Base*, const UEdGraphPin*> UnderOf; // The pose a node's layer was put over, that its states show
	TMap<const UAnimStateNodeBase*, FPurrAnimGraph::FPlace>* Places = nullptr; // Of the state machine whose ways are read
	const UAnimStateNodeBase* Asking = nullptr; // Whose way out is read
	const UAnimStateTransitionNode* Way = nullptr;
	TArray<FGroup> Groups;
	TArray<FRound> Rounds; // Those the match has sequences of
	TArray<const UAnimGraphNode_Base*> Passed; // What the match plays the pose past
	TArray<const UEdGraphNode*> Met; // All it read: nodes, the results of states and ways between them
	TSet<const UObject*> Said;
	TArray<const UObject*> Reading; // Against a pose that's cached in itself
};
