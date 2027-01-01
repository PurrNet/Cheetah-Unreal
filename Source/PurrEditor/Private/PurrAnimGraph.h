#pragma once

#include "CoreMinimal.h"

class UAnimBlueprint;
class UAnimSequenceBase;
class UEdGraphNode;
class USkeletalMesh;

/** An Animation Blueprint as the match's animator plays it (packages/animator/animator.purr): what its graphs say, with no graph left. */
struct FPurrAnimGraph
{
	static constexpr int32 EasePoints = 33;

	enum class EKind : uint8 { Float, Int, Bool };
	enum class EMeasure : uint8 { Parameter, Seconds, Part, Left, PartLeft, Ending, InState };
	enum class EMode : uint8 { If, IfNot, Greater, Less, Equals, NotEqual, GreaterOrEqual, LessOrEqual };
	enum class EBlending : uint8 { Override, AdditiveOnParent, AdditiveOnMesh, OverrideOnMesh };
	enum class EMotion : uint8 { Clip, Blend1D, Triangles2D, Direct };
	enum class ELeads : uint8 { ByWeight, Always, Never, Alone };
	enum class ETakes : uint8 { Part, Whole, Cubic }; // Of a transition's Duration, by what's left of where it goes to show
	enum class ETells : uint8 { Each, All, Most, None }; // Which of a blend's sequences send their notifies
	// How an evaluator gets to its time, for its notifies and root motion: straight, with none of either, the shorter way
	// round its loop, or always forwards round it
	enum class EWay : uint8 { Straight, None, Nearest, Forwards };

	struct FParameter
	{
		FString Name; // Empty for a number a graph has where the match takes a parameter
		EKind Kind = EKind::Float;
		double Value = 0;
	};
	struct FCondition
	{
		EMeasure Of = EMeasure::Parameter;
		EMode Mode = EMode::If;
		int32 Parameter = 0;
		double Threshold = 0;
		int32 Against = INDEX_NONE; // A parameter, in the threshold's place
	};
	using FClause = TArray<FCondition>; // All of them
	struct FPlace // Where a transition goes: a state, or a state machine in one's place
	{
		int32 State = INDEX_NONE, Machine = INDEX_NONE;
	};
	struct FTransition
	{
		FPlace To;
		FClause When;
		double Duration = 0;
		int32 Ease = INDEX_NONE;
		ETakes Takes = ETakes::Part;
		bool bEarly = false; // It's done when its first condition's time is, however late it was taken
		bool bStops = false; // It stays as far as it was once it's interrupted
		bool bAgain = false; // It's taken to the state it's from too
	};
	struct FState
	{
		FString Name, Path;
		int32 Machine = 0;
		int32 Motion = INDEX_NONE; // None shows what's under the layer
		int32 Added = INDEX_NONE;  // Differences on top of that
		bool bAddedOnMesh = false;
		double Speed = 1, Start = 0;
		int32 SpeedParameter = INDEX_NONE;
		int32 TimeParameter = INDEX_NONE; // Which is how far through it is, times TimeScale
		double TimeScale = 1;
		int32 Group = INDEX_NONE; // The sync group it's kept in step with
		ELeads Leads = ELeads::ByWeight;
		bool bJoinsLate = false; // ...once it's wholly blended in
		bool bStartsOver = false; // Entered from its start even where it shows still
		bool bWaits = false; // ...and one that was left is entered where it was
		EWay Way = EWay::Straight;
		double StartsFrom = -1; // Where that time goes from as it's entered: none is where it's put
		TArray<FTransition> Out;
	};
	struct FMachine
	{
		int32 Parent = INDEX_NONE, Default = INDEX_NONE;
		bool bStartsOver = false, bWaits = false; // As a state's
		TArray<FTransition> Entries;
	};
	struct FLayer
	{
		FString Name;
		int32 Machine = 0;
		EBlending Blending = EBlending::Override;
		TArray<float> Shares; // The part of it each bone takes, none where that's all of it
		double Weight = 1;
		int32 WeightParameter = INDEX_NONE;
		int32 Synced = INDEX_NONE; // It plays that layer's states again
		int32 Steps = 3; // How many transitions it takes in a tick at most
		bool bJumps = false; // ...with no blend in its first
		bool bStartsOver = false; // It's at its start when it shows again, and else where it was
		bool bTicks = false; // It goes on where it doesn't show too
		int32 Hides = INDEX_NONE; // The first of the layers under it that wait while it shows whole
	};
	struct FChild
	{
		int32 Motion = INDEX_NONE;
		FVector2D Place = FVector2D::ZeroVector;
		double Rate = 1, Start = 0;
		int32 Weight = INDEX_NONE; // A Direct one's, a parameter
	};
	struct FMotion
	{
		EMotion Kind = EMotion::Clip;
		int32 Clip = INDEX_NONE;
		int32 X = INDEX_NONE, Y = INDEX_NONE;
		TArray<FChild> Children;
		bool bNormalized = false;
		// Where the parameters go, and the triangles of a Triangles2D's children
		bool bPlane = false, bWrapX = false, bWrapY = false;
		FVector2D Low = FVector2D::ZeroVector, High = FVector2D::ZeroVector;
		TArray<int32> Triangles;
		TArray<FVector2D> Marks; // A clip's sync markers: how far through is what it's in step with (X), and it (Y), and the first again a round later
		int32 Round = 0; // Which round they're matched by: sequences of two aren't in step by their markers
		bool bLed = false; // A blend that goes at the pace of its sequence with markers it shows most
		bool bPaces = false; // One whose length is what its sequences' paces blend to, and not their lengths
		ETells Tells = ETells::Each;
	};
	struct FClip
	{
		const UAnimSequenceBase* Of = nullptr; // None is the reference pose
		bool bLoop = false, bAdds = false;
		int32 Frame = INDEX_NONE; // The one it holds
		bool operator==(const FClip& Other) const { return Of == Other.Of && bLoop == Other.bLoop && bAdds == Other.bAdds && Frame == Other.Frame; }
	};
	struct FSlot
	{
		FName Name;
		TArray<float> Shares;
	};
	struct FBone
	{
		FName Name;
		int32 Parent = INDEX_NONE;
		FTransform Rest;
	};
	struct FNotify // That a state sends as it's entered or left
	{
		int32 State = 0;
		bool bEntered = true;
		FName Name;
	};
	struct FUnsent // ...or that the match has no moment for
	{
		FName Name;
		TWeakObjectPtr<const UEdGraphNode> Node;
	};

	TArray<FBone> Bones; // Its own first: the mesh on its Actor. Then the mesh's, and its sockets
	TArray<FParameter> Parameters;
	TArray<FLayer> Layers;
	TArray<FMachine> Machines;
	TArray<FState> States;
	TArray<FMotion> Motions;
	TArray<FClip> Clips;
	TArray<TArray<float>> Eases;
	int32 Groups = 0;
	TArray<FSlot> Slots;
	TArray<FNotify> Notifies;
	TArray<FUnsent> Unsent;
	bool bExtractsRoot = false; // The poses have their root where it starts
	bool bMovesActor = false;   // ...and the Actor goes where it went

	/** Reads one for a mesh. False where a graph has what the match can't do, which was said of its node. */
	bool Read(const UAnimBlueprint* Blueprint, const USkeletalMesh* Mesh, const FTransform& OnActor);
};
