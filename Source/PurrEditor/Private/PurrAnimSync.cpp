// What an Animation Blueprint keeps in step: sync groups, and the sync markers sequences are matched by

#include "PurrAnimReader.h"

#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimNode_SequencePlayer.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "EdGraph/EdGraph.h"

using ELeads = FPurrAnimGraph::ELeads;

namespace
{
	TArray<FAnimSyncMarker> MarkersOf(const UAnimSequenceBase* Of)
	{
		const UAnimSequence* Its = Cast<UAnimSequence>(Of);
		TArray<FAnimSyncMarker> Out = Its ? Its->AuthoredSyncMarkers : TArray<FAnimSyncMarker>();
		Out.StableSort([](const FAnimSyncMarker& A, const FAnimSyncMarker& B) { return A.Time < B.Time; });
		return Out;
	}

	double Part(const FAnimSyncMarker& One, const UAnimSequenceBase* Of)
	{
		return FMath::Clamp(One.Time / FMath::Max(double(Of->GetPlayLength()), UE_SMALL_NUMBER), 0.0, 1.0);
	}

	// Where a loop's markers and rounds of it have one of a round's, that many past its first
	double Around(const TArray<double>& At, int32 Index)
	{
		return At[Index % At.Num()] + Index / At.Num();
	}
}

// The round of markers sequences are matched by. The one with the most of them keeps time. None where they have no marker in
// common, or one has them in another order: a walk of Left Right Left Right and a run of three such steps are alike.
// bAlike: ...or one has a marker others haven't, as a blend space asks
FPurrAnimReader::FRound FPurrAnimReader::RoundOf(const TArray<const UAnimSequenceBase*>& All, bool bLoop, bool bAlike)
{
	constexpr int64 Longest = 4096; // Past it they have no steps in common to speak of
	TSet<FName> Shared;
	bool bAny = false;
	for (const UAnimSequenceBase* One : All)
	{
		TSet<FName> Its;
		for (const FAnimSyncMarker& Marker : MarkersOf(One)) Its.Add(Marker.MarkerName);
		if (Its.Num())
		{
			if (bAlike && bAny && (Its.Num() != Shared.Num() || !Its.Includes(Shared)))
			{
				return FRound();
			}
			Shared = bAny ? Shared.Intersect(Its) : Its;
			bAny = true;
		}
	}
	FRound Out;
	Out.bLoop = bLoop;
	int32 Many = 1;
	for (const UAnimSequenceBase* One : All)
	{
		FRound Its;
		for (const FAnimSyncMarker& Marker : MarkersOf(One))
		{
			if (Shared.Contains(Marker.MarkerName))
			{
				Its.Names.Add(Marker.MarkerName);
				Its.At.Add(Part(Marker, One));
			}
		}
		if (Its.Names.IsEmpty())
		{
			continue;
		}
		if (bAlike && !bLoop && Out.Names.Num() && Its.Names.Num() != Out.Names.Num())
		{
			return FRound();
		}
		const int64 Together = int64(Many) / FMath::GreatestCommonDivisor(Many, Its.Names.Num()) * Its.Names.Num();
		if (Together > Longest)
		{
			return FRound();
		}
		Many = int32(Together);
		if (Its.Names.Num() > Out.Names.Num())
		{
			Out.Names = MoveTemp(Its.Names);
			Out.At = MoveTemp(Its.At);
		}
	}
	if (const int32 Has = Out.Names.Num(); bLoop && Has)
	{
		const TArray<double> Its = MoveTemp(Out.At);
		Out.Turns = Many / Has;
		Out.At.Reset();
		for (int32 k = 0; k < Many; k++)
		{
			if (k >= Has) Out.Names.Add(FName(Out.Names[k % Has]));
			Out.At.Add(Around(Its, k) / Out.Turns);
		}
	}
	for (const UAnimSequenceBase* One : All)
	{
		const TArray<FAnimSyncMarker> Its = MarkersOf(One);
		if (Out.Names.Num() && Its.ContainsByPredicate([&Out](const FAnimSyncMarker& Marker) { return Out.Names.Contains(Marker.MarkerName); }) && MarksOf(One, Out).IsEmpty())
		{
			return FRound();
		}
	}
	return Out;
}

// Where a sequence is as what keeps a round's time is at each of its markers, with the first again a round later. None where
// it has none of them, or not in that order
TArray<FVector2D> FPurrAnimReader::MarksOf(const UAnimSequenceBase* Of, const FRound& Round)
{
	TArray<FName> Names;
	TArray<double> At;
	for (const FAnimSyncMarker& Marker : MarkersOf(Of))
	{
		if (Round.Names.Contains(Marker.MarkerName))
		{
			Names.Add(Marker.MarkerName);
			At.Add(Part(Marker, Of));
		}
	}
	const int32 Many = Round.Names.Num();
	TArray<FVector2D> Out;
	if (Names.IsEmpty() || Many % Names.Num() != 0)
	{
		return Out;
	}
	if (!Round.bLoop) // From its start to its end, once
	{
		if (Names == Round.Names)
		{
			Out.Add(FVector2D::ZeroVector);
			for (int32 i = 0; i < Many; i++) Out.Add(FVector2D(Round.At[i], At[i]));
			Out.Add(FVector2D::UnitVector);
		}
		return Out;
	}
	// The markers may start at another of the round. Where more than one would do, the nearest to being as far through
	int32 First = INDEX_NONE;
	double Nearest = 0;
	for (int32 i = 0; i < Names.Num(); i++)
	{
		bool bSame = true;
		for (int32 k = 0; k < Many && bSame; k++) bSame = Names[(i + k) % Names.Num()] == Round.Names[k];
		double Off = At[i] - Round.At[0] * Round.Turns;
		Off = FMath::Abs(Off - FMath::RoundToDouble(Off));
		if (bSame && (First == INDEX_NONE || Off < Nearest))
		{
			First = i;
			Nearest = Off;
		}
	}
	for (int32 k = 0; First != INDEX_NONE && k <= Many; k++)
	{
		Out.Add(FVector2D(Around(Round.At, k), Around(At, First + k)));
	}
	return Out;
}

// A player's sync group, none where it's in none or is alone in it
void FPurrAnimReader::GroupOf(const UAnimGraphNode_Base* Node, FTiming& How) const
{
	How.Group = INDEX_NONE;
	const FAnimNode_AssetPlayerBase* Player = nullptr;
	if (const UAnimGraphNode_SequencePlayer* Sequence = Cast<UAnimGraphNode_SequencePlayer>(Node))
	{
		Player = &Sequence->Node;
	}
	else if (const UAnimGraphNode_BlendSpacePlayer* Space = Cast<UAnimGraphNode_BlendSpacePlayer>(Node))
	{
		Player = &Space->Node;
	}
	if (!Player || Player->GetGroupMethod() != EAnimSyncMethod::SyncGroup)
	{
		return;
	}
	const FName Name = Player->GetGroupName();
	How.Group = Groups.IndexOfByPredicate([Name](const FGroup& One) { return One.Name == Name; });
	switch (Player->GetGroupRole())
	{
	case EAnimGroupRole::AlwaysFollower: How.Leads = ELeads::Never; break;
	case EAnimGroupRole::AlwaysLeader: How.Leads = ELeads::Always; break;
	case EAnimGroupRole::ExclusiveAlwaysLeader: How.Leads = ELeads::Alone; break;
	case EAnimGroupRole::TransitionFollower: How.Leads = ELeads::Never; How.bJoinsLate = true; break;
	case EAnimGroupRole::TransitionLeader: How.bJoinsLate = true; break;
	default: break;
	}
}

// The sync groups with more than one player, and the markers the sequences of each are matched by
void FPurrAnimReader::ReadGroups()
{
	struct FHas
	{
		int32 Players = 0;
		const UEdGraphNode* First = nullptr;
		TArray<const UAnimSequenceBase*> Loops, Once;
	};
	TMap<FName, FHas> All;
	TArray<UEdGraph*> Graphs;
	Drawn->GetAllGraphs(Graphs);
	for (const UEdGraph* Graph : Graphs)
	{
		for (const UEdGraphNode* One : Graph->Nodes)
		{
			const UAnimGraphNode_SequencePlayer* Sequence = Cast<UAnimGraphNode_SequencePlayer>(One);
			const UAnimGraphNode_BlendSpacePlayer* Space = Cast<UAnimGraphNode_BlendSpacePlayer>(One);
			const FAnimNode_AssetPlayerBase* Player = Sequence ? static_cast<const FAnimNode_AssetPlayerBase*>(&Sequence->Node) : Space ? &Space->Node : nullptr;
			if (!Player || Player->GetGroupMethod() != EAnimSyncMethod::SyncGroup || Player->GetGroupName().IsNone())
			{
				continue;
			}
			FHas& Has = All.FindOrAdd(Player->GetGroupName());
			Has.Players++;
			Has.First = Has.First ? Has.First : One;
			const UAnimGraphNode_Base* Node = CastChecked<UAnimGraphNode_Base>(One);
			const UAnimationAsset* Asset = AssetOf(Node, nullptr);
			TArray<const UAnimSequenceBase*>& Its = HasLoop(Node) ? Has.Loops : Has.Once;
			if (const UAnimSequenceBase* Alone = Cast<UAnimSequenceBase>(Asset))
			{
				Its.AddUnique(Alone);
			}
			else if (const UBlendSpace* Blends = Cast<UBlendSpace>(Asset))
			{
				for (const FBlendSample& Sample : Blends->GetBlendSamples())
				{
					if (Sample.Animation) Its.AddUnique(Sample.Animation);
				}
			}
		}
	}
	for (const TPair<FName, FHas>& One : All)
	{
		if (One.Value.Players > 1)
		{
			FGroup& New = Groups.AddDefaulted_GetRef();
			New.Name = One.Key;
			const TArray<const UAnimSequenceBase*>& Its = One.Value.Loops.Num() ? One.Value.Loops : One.Value.Once;
			New.Round = RoundOf(Its, One.Value.Loops.Num() != 0, false);
			if (New.Round.Names.IsEmpty() && Its.ContainsByPredicate([](const UAnimSequenceBase* Has) { return MarkersOf(Has).Num() != 0; }))
			{
				Warn(One.Value.First, FString::Printf(TEXT("The sequences of the sync group %s have sync markers of other names or in another order, so the match keeps them in step by how far through each is. Give them the same markers in the same order."), *One.Key.ToString()));
			}
		}
	}
	Into.Groups = Groups.Num();
}

// Whether a player's animation loops, as its node has it with no variable
bool FPurrAnimReader::HasLoop(const UAnimGraphNode_Base* Node)
{
	const FString Name = Node->IsA<UAnimGraphNode_SequencePlayer>() ? TEXT("bLoopAnimation") : TEXT("bLoop");
	const UEdGraphPin* Pin = Node->FindPin(FName(*Name), EGPD_Input);
	return (Pin && Pin->LinkedTo.Num()) || Value(Node, Name).Is != 0;
}

// The round a player's sequences are matched by: its group's
const FPurrAnimReader::FRound* FPurrAnimReader::RoundFor(const UAnimGraphNode_Base* Node, const FTiming& How, const UAnimSequenceBase* Of, bool bLoop)
{
	const FRound* Round = Groups.IsValidIndex(How.Group) && Groups[How.Group].Round.Names.Num() ? &Groups[How.Group].Round : nullptr;
	if (Round && Round->bLoop && !bLoop)
	{
		if (MarkersOf(Of).ContainsByPredicate([Round](const FAnimSyncMarker& One) { return Round->Names.Contains(One.MarkerName); }))
		{
			Fail(Node, FString::Printf(TEXT("%s plays once, and the sync group %s has sequences that loop, which the match keeps in step by the sync markers of a loop. Loop it, or take it out of the group."), *Of->GetName(), *Groups[How.Group].Name.ToString()));
		}
		return nullptr;
	}
	return Round;
}
