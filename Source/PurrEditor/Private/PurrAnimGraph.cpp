#include "PurrAnimGraph.h"
#include "PurrAnimReader.h"
#include "PurrIgnored.h"

#include "AnimGraphNode_ApplyAdditive.h"
#include "AnimGraphNode_ApplyMeshSpaceAdditive.h"
#include "AnimGraphNode_BlendListByBool.h"
#include "AnimGraphNode_BlendListByEnum.h"
#include "AnimGraphNode_BlendListByInt.h"
#include "AnimGraphNode_BlendSpaceEvaluator.h"
#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_ComponentToLocalSpace.h"
#include "AnimGraphNode_DeadBlending.h"
#include "AnimGraphNode_Inertialization.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_LinkedAnimGraphBase.h"
#include "AnimGraphNode_LinkedInputPose.h"
#include "AnimGraphNode_LocalToComponentSpace.h"
#include "AnimGraphNode_MeshRefPose.h"
#include "AnimGraphNode_MultiWayBlend.h"
#include "AnimGraphNode_RandomPlayer.h"
#include "AnimGraphNode_RefPoseBase.h"
#include "AnimGraphNode_Root.h"
#include "AnimGraphNode_RotationOffsetBlendSpace.h"
#include "AnimGraphNode_SaveCachedPose.h"
#include "AnimGraphNode_SequenceEvaluator.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_Slot.h"
#include "AnimGraphNode_StateMachineBase.h"
#include "AnimGraphNode_StateResult.h"
#include "AnimGraphNode_TwoWayBlend.h"
#include "AnimGraphNode_UseCachedPose.h"
#include "AnimStateAliasNode.h"
#include "AnimStateConduitNode.h"
#include "AnimStateEntryNode.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimSequence.h"
#include "Animation/BlendSpace.h"
#include "Animation/BlendSpace1D.h"
#include "AnimationGraphSchema.h"
#include "AnimationRuntime.h"
#include "AnimationStateMachineGraph.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "K2Node_Knot.h"
#include "K2Node_VariableGet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/EngineVersionComparison.h"

using EMode = FPurrAnimGraph::EMode;
using EMeasure = FPurrAnimGraph::EMeasure;
using EBlending = FPurrAnimGraph::EBlending;
using EMotion = FPurrAnimGraph::EMotion;
using EWay = FPurrAnimGraph::EWay;
using FPlace = FPurrAnimGraph::FPlace;
using FTransition = FPurrAnimGraph::FTransition;

namespace
{
	// One of an animation node's settings that aren't a pin's or a variable's
	template <typename T>
	const T* Setting(const UAnimGraphNode_Base* Node, const TCHAR* Name)
	{
		const FStructProperty* Whole = Node->GetFNodeProperty();
		const FProperty* Its = Whole ? FindFProperty<FProperty>(Whole->Struct, Name) : nullptr;
		return Its ? Its->ContainerPtrToValuePtr<T>(Whole->ContainerPtrToValuePtr<void>(Node)) : nullptr;
	}

	TArray<const UEdGraphPin*> PosesOf(const UAnimGraphNode_Base* Node)
	{
		TArray<const UEdGraphPin*> Out;
		for (const UEdGraphPin* Pin : Node->Pins)
		{
			if (Pin->Direction == EGPD_Input && UAnimationGraphSchema::IsPosePin(Pin->PinType))
			{
				Out.Add(Pin);
			}
		}
		return Out;
	}

	// Whether it puts differences on a pose, and that pose's pin
	const TCHAR* BaseOf(const UAnimGraphNode_Base* Node)
	{
		return Node->IsA<UAnimGraphNode_ApplyAdditive>() || Node->IsA<UAnimGraphNode_ApplyMeshSpaceAdditive>() ? TEXT("Base")
			: Node->IsA<UAnimGraphNode_RotationOffsetBlendSpace>() ? TEXT("BasePose") : nullptr;
	}

	bool IsPlayer(const UAnimGraphNode_Base* Node)
	{
		return Node->IsA<UAnimGraphNode_SequencePlayer>() || Node->IsA<UAnimGraphNode_SequenceEvaluator>() || Node->IsA<UAnimGraphNode_BlendSpacePlayer>()
			|| Node->IsA<UAnimGraphNode_BlendSpaceEvaluator>() || Node->IsA<UAnimGraphNode_RotationOffsetBlendSpace>();
	}

	bool HasBool(const UAnimGraphNode_Base* Node, const TCHAR* Name)
	{
		const FStructProperty* Whole = Node->GetFNodeProperty();
		const FBoolProperty* Its = Whole ? FindFProperty<FBoolProperty>(Whole->Struct, Name) : nullptr;
		return Its && Its->GetPropertyValue_InContainer(Whole->ContainerPtrToValuePtr<void>(Node));
	}

	// Whether some bones go to what a blend space says at a speed of their own
	bool SmoothsBones(const UBlendSpace* Space)
	{
		const UClass* const In = UBlendSpace::StaticClass();
		const FEnumProperty* const Mode = FindFProperty<FEnumProperty>(In, TEXT("PerBoneBlendMode"));
		if (Mode && Mode->GetUnderlyingProperty()->GetSignedIntPropertyValue(Mode->ContainerPtrToValuePtr<void>(Space)) != 0) // By a blend profile
		{
			const FStructProperty* const Its = FindFProperty<FStructProperty>(In, TEXT("PerBoneBlendProfile"));
			const void* const At = Its ? Its->ContainerPtrToValuePtr<void>(Space) : nullptr;
			const FObjectProperty* const Profile = At ? FindFProperty<FObjectProperty>(Its->Struct, TEXT("BlendProfile")) : nullptr;
			const FFloatProperty* const Speed = At ? FindFProperty<FFloatProperty>(Its->Struct, TEXT("TargetWeightInterpolationSpeedPerSec")) : nullptr;
			return Profile && Speed && Profile->GetObjectPropertyValue_InContainer(At) && Speed->GetPropertyValue_InContainer(At) > 0;
		}
		const FArrayProperty* const Bones = FindFProperty<FArrayProperty>(In, TEXT("ManualPerBoneOverrides"));
		const TArray<FPerBoneInterpolation>* const All = Bones ? Bones->ContainerPtrToValuePtr<TArray<FPerBoneInterpolation>>(Space) : nullptr;
		return All && All->ContainsByPredicate([](const FPerBoneInterpolation& One) { return One.InterpolationSpeedPerSec > 0; });
	}
}

FPurrAnimReader::FPurrAnimReader(const UAnimBlueprint* InBlueprint, const USkeletalMesh* InMesh, FPurrAnimGraph& InInto)
	: Blueprint(InBlueprint), Mesh(InMesh), Into(InInto)
{
}

bool FPurrAnimGraph::Read(const UAnimBlueprint* Blueprint, const USkeletalMesh* Mesh, const FTransform& OnActor)
{
	return FPurrAnimReader(Blueprint, Mesh, *this).Read(OnActor);
}

bool FPurrAnimReader::Read(const FTransform& OnActor)
{
	const UAnimGraphNode_Root* Root = nullptr;
	for (const UAnimBlueprint* One = Blueprint; One && !Root; One = UAnimBlueprint::GetParentAnimBlueprint(One))
	{
		for (const UEdGraph* Graph : One->FunctionGraphs)
		{
			for (const UEdGraphNode* Node : Graph && Graph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph ? Graph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
			{
				const UAnimGraphNode_Root* Its = Cast<UAnimGraphNode_Root>(Node);
				if (Its && PosesOf(Its).Num() && PosesOf(Its)[0]->LinkedTo.Num())
				{
					Root = Its;
					Drawn = One;
				}
			}
		}
	}
	const UAnimInstance* Defaults = Blueprint->GeneratedClass ? Cast<UAnimInstance>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
	Into.bExtractsRoot = Defaults && Defaults->ShouldExtractRootMotion();
	Into.bMovesActor = Defaults && Defaults->RootMotionMode == ERootMotionMode::RootMotionFromEverything;
	AddBones(OnActor);
	AddParameters();
	Within.Init(1, Into.Bones.Num());
	if (Root)
	{
		ReadGroups();
		Met.Add(Root);
		Stack(PosesOf(Root)[0], nullptr);
	}
	AddBase();
	SayPassed();
	SayIgnored();
	return bRead;
}

void FPurrAnimReader::AddBones(const FTransform& OnActor)
{
	FPurrAnimGraph::FBone& Its = Into.Bones.AddDefaulted_GetRef();
	Its.Rest = OnActor;
	const FReferenceSkeleton& Skeleton = Mesh->GetRefSkeleton();
	for (int32 i = 0; i < Skeleton.GetNum(); i++)
	{
		FPurrAnimGraph::FBone& One = Into.Bones.AddDefaulted_GetRef();
		One.Name = Skeleton.GetRefBoneInfo()[i].Name;
		One.Parent = Skeleton.GetRefBoneInfo()[i].ParentIndex + 1;
		One.Rest = Skeleton.GetRefBonePose()[i];
	}
	for (const USkeletalMeshSocket* Socket : Mesh->GetActiveSocketList())
	{
		const int32 On = Socket ? Skeleton.FindBoneIndex(Socket->BoneName) : INDEX_NONE;
		if (On != INDEX_NONE && !Into.Bones.ContainsByPredicate([Socket](const FPurrAnimGraph::FBone& One) { return One.Name == Socket->SocketName; }))
		{
			FPurrAnimGraph::FBone& One = Into.Bones.AddDefaulted_GetRef();
			One.Name = Socket->SocketName;
			One.Parent = On + 1;
			One.Rest = Socket->GetSocketLocalTransform();
		}
	}
}

// ---- The poses

const UEdGraphPin* FPurrAnimReader::InputOf(const UAnimGraphNode_Base* Node, const TCHAR* Name) const
{
	return Node->FindPin(FName(Name), EGPD_Input);
}

// What makes a pose. None for the reference pose, which one with no wire is too
const UAnimGraphNode_Base* FPurrAnimReader::Peel(const UEdGraphPin* Pose, bool bSays, bool* bCached)
{
	for (int32 i = 0; Pose && Pose->LinkedTo.Num() && i < 256; i++)
	{
		const UEdGraphNode* From = Pose->LinkedTo[0]->GetOwningNode();
		if (const UK2Node_Knot* Knot = Cast<UK2Node_Knot>(From))
		{
			Pose = Knot->GetInputPin();
			continue;
		}
		const UAnimGraphNode_Base* Node = Cast<UAnimGraphNode_Base>(From);
		if (!Node || Node->IsA<UAnimGraphNode_RefPoseBase>() || Node->IsA<UAnimGraphNode_MeshRefPose>())
		{
			return nullptr;
		}
		if (bSays) Met.AddUnique(Node);
		const TArray<const UEdGraphPin*> Poses = PosesOf(Node);
		if (Node->IsA<UAnimGraphNode_Slot>())
		{
			const FName* Name = Setting<FName>(Node, TEXT("SlotName"));
			if (bSays && (bInState || bAdds))
			{
				Fail(Node, TEXT("The match plays montages over the whole pose of the AnimGraph, and this Slot is inside a state or in what's added to a pose. Move it out into the AnimGraph, after the state machine."));
			}
			else if (bSays && Name)
			{
				FPurrAnimGraph::FSlot* Slot = Into.Slots.FindByPredicate([Name](const FPurrAnimGraph::FSlot& One) { return One.Name == *Name; });
				if (!Slot)
				{
					Slot = &Into.Slots.AddDefaulted_GetRef();
					Slot->Name = *Name;
					Slot->Shares.Init(0, Into.Bones.Num());
				}
				for (int32 b = 0; b < Within.Num(); b++)
				{
					Slot->Shares[b] = FMath::Min(Slot->Shares[b] + Within[b], 1.f);
				}
			}
			Pose = InputOf(Node, TEXT("Source"));
			continue;
		}
		if (const UAnimGraphNode_UseCachedPose* Use = Cast<UAnimGraphNode_UseCachedPose>(Node))
		{
			const UAnimGraphNode_SaveCachedPose* Save = Use->SaveCachedPoseNode.Get();
			if (!Save) // Not found yet since it was loaded
			{
				const FStrProperty* Its = FindFProperty<FStrProperty>(UAnimGraphNode_UseCachedPose::StaticClass(), TEXT("NameOfCache"));
				const FString Name = Its ? Its->GetPropertyValue_InContainer(Use) : FString();
				TArray<UAnimGraphNode_SaveCachedPose*> All;
				FBlueprintEditorUtils::GetAllNodesOfClass(Drawn, All);
				UAnimGraphNode_SaveCachedPose** Found = All.FindByPredicate([&Name](const UAnimGraphNode_SaveCachedPose* One) { return One->CacheName == Name; });
				Save = Found ? *Found : nullptr;
			}
			if (!Save)
			{
				if (bSays) Fail(Node, TEXT("There's no Save Cached Pose of this one's name in the Animation Blueprint. Pick one that's there."));
				return nullptr;
			}
			if (bSays) Met.AddUnique(Save);
			if (bCached) *bCached = true;
			Pose = PosesOf(Save).Num() ? PosesOf(Save)[0] : nullptr;
			continue;
		}
		if (Node->IsA<UAnimGraphNode_LinkedAnimGraphBase>() || Node->IsA<UAnimGraphNode_LinkedInputPose>())
		{
			if (bSays) Fail(Node, TEXT("The match reads one Animation Blueprint, its own AnimGraph, and not the ones it links to. Draw what they do in this one's AnimGraph."));
			return nullptr;
		}
		if (IsPlayer(Node) || IsMachine(Node) || BaseOf(Node) || Node->IsA<UAnimGraphNode_LayeredBoneBlend>() || Node->IsA<UAnimGraphNode_TwoWayBlend>() || Node->IsA<UAnimGraphNode_MultiWayBlend>())
		{
			return Node;
		}
		if (Poses.Num() == 1)
		{
			// What only smooths a blend, or says whose space a pose is in, says nothing of the pose
			if (!Node->IsA<UAnimGraphNode_Inertialization>() && !Node->IsA<UAnimGraphNode_DeadBlending>() && !Node->IsA<UAnimGraphNode_LocalToComponentSpace>()
				&& !Node->IsA<UAnimGraphNode_ComponentToLocalSpace>())
			{
				Passed.AddUnique(Node);
			}
			Pose = Poses[0];
			continue;
		}
		if (bSays)
		{
			const FString Title = Node->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" "));
			Fail(Node, Node->IsA<UAnimGraphNode_RandomPlayer>()
				? FString(TEXT("Every machine plays the match's animations the same way, and this one picks by itself. Pick in simulated code: set an integer variable with Match::Random, and give a Blend Poses by Int each of these."))
				: FString::Printf(TEXT("The match doesn't have %s. It plays Sequences, Blend Spaces and Aim Offsets, State Machines, Blend Poses by Bool, Int and Enum, Blend, Layered Blend per Bone and Apply Additive. Make the pose of those."), *Title));
		}
		return nullptr;
	}
	return nullptr;
}

void FPurrAnimReader::SayPassed()
{
	TArray<FString> Names;
	for (const UAnimGraphNode_Base* One : Passed)
	{
		Names.AddUnique(One->GetNodeTitle(ENodeTitleType::ListView).ToString().Replace(TEXT("\n"), TEXT(" ")));
	}
	if (Names.Num())
	{
		Warn(Passed[0], FString::Printf(TEXT("The match plays its pose without %s, and so does this machine. Move what only changes how it looks to the Skeletal Mesh's Post Process Animation Blueprint, which goes over the pose the match plays."), *FString::Join(Names, TEXT(", "))));
	}
}

void FPurrAnimReader::SayIgnored()
{
	for (const UEdGraphNode* One : Met)
	{
		const UAnimGraphNode_SequenceEvaluator* Sequence = Cast<UAnimGraphNode_SequenceEvaluator>(One);
		const UAnimGraphNode_BlendSpaceEvaluator* Space = Cast<UAnimGraphNode_BlendSpaceEvaluator>(One);
		const FAnimNode_AssetPlayerBase* Put = Sequence ? static_cast<const FAnimNode_AssetPlayerBase*>(&Sequence->Node) : Space ? &Space->Node : nullptr;
		if (Put && Put->GetGroupMethod() == EAnimSyncMethod::SyncGroup && !Put->GetGroupName().IsNone())
		{
			Warn(One, TEXT("The match keeps no evaluator in step with a sync group. Clear its Group Name."));
		}
		if (const FString Has = Passed.Contains(One) ? FString() : FPurrIgnored::OfNode(*One, Into.bExtractsRoot); !Has.IsEmpty())
		{
			Warn(One, TEXT("This has ") + Has);
		}
	}
}

bool FPurrAnimReader::IsMachine(const UAnimGraphNode_Base* Node)
{
	return Node->IsA<UAnimGraphNode_StateMachineBase>() || Node->IsA<UAnimGraphNode_BlendListByBool>() || Node->IsA<UAnimGraphNode_BlendListByInt>() || Node->IsA<UAnimGraphNode_BlendListByEnum>();
}

FString FPurrAnimReader::NameOf(const UAnimGraphNode_Base* Node)
{
	if (const UAnimGraphNode_StateMachineBase* Machine = Cast<UAnimGraphNode_StateMachineBase>(Node))
	{
		return const_cast<UAnimGraphNode_StateMachineBase*>(Machine)->GetStateMachineName();
	}
	if (IsPlayer(Node))
	{
		const UAnimationAsset* Asset = AssetOf(Node, nullptr);
		return Asset ? Asset->GetName() : TEXT("Pose");
	}
	for (const TCHAR* Setting : { TEXT("bActiveValue"), TEXT("ActiveChildIndex"), TEXT("ActiveEnumValue") }) // What a choice is by names it
	{
		const FValue Is = IsMachine(Node) && Node->FindPin(FName(Setting), EGPD_Input) ? Value(Node, Setting) : FValue();
		if (Is.Parameter != INDEX_NONE)
		{
			return Into.Parameters[Is.Parameter].Name;
		}
	}
	return TEXT("Blend");
}

FString FPurrAnimReader::Unique(const FString& Name) const
{
	FString Out = Name;
	for (int32 i = 2; Into.Layers.ContainsByPredicate([&Out](const FPurrAnimGraph::FLayer& One) { return One.Name.Equals(Out, ESearchCase::IgnoreCase); }); i++)
	{
		Out = FString::Printf(TEXT("%s %d"), *Name, i);
	}
	return Out;
}

// ---- Layers: what the AnimGraph puts over what

int32 FPurrAnimReader::AddLayer(const FString& Name)
{
	FPurrAnimGraph::FLayer& Layer = Into.Layers.AddDefaulted_GetRef();
	Layer.Name = Name;
	Layer.Machine = Into.Machines.AddDefaulted();
	return Into.Layers.Num() - 1;
}

int32 FPurrAnimReader::AddState(int32 Machine, const FString& Name, const FString& On, int32 Motion, const FTiming& How)
{
	const int32 Out = Into.States.AddDefaulted();
	FPurrAnimGraph::FState& State = Into.States[Out];
	State.Name = Name;
	State.Path = On + TEXT(".") + Name;
	State.Machine = Machine;
	State.Motion = Motion;
	State.Speed = How.Speed;
	State.Start = How.Start;
	State.SpeedParameter = How.SpeedParameter;
	State.TimeParameter = How.TimeParameter;
	State.TimeScale = How.TimeScale;
	State.Group = How.Group;
	State.Leads = How.Leads;
	State.bJoinsLate = How.bJoinsLate;
	State.Way = How.Way;
	State.StartsFrom = How.StartsFrom;
	State.bWaits = How.bWaits;
	if (Into.Machines[Machine].Default == INDEX_NONE)
	{
		Into.Machines[Machine].Default = Out;
	}
	return Out;
}

void FPurrAnimReader::AddBase()
{
	if (Into.Layers.IsEmpty())
	{
		const FString Name = TEXT("Reference Pose");
		AddState(Into.Layers[AddLayer(Name)].Machine, Name, Name, INDEX_NONE, FTiming());
	}
}

// Puts a pose over what's there, which is Below's
void FPurrAnimReader::Stack(const UEdGraphPin* Pose, const UAnimGraphNode_Base* Below)
{
	const UAnimGraphNode_Base* Node = Peel(Pose, true);
	if (Node == Below || Reading.Contains(Node))
	{
		return;
	}
	if (!Node) // The reference pose, over another
	{
		const FString Name = Unique(TEXT("Reference Pose"));
		AddState(Into.Layers[AddLayer(Name)].Machine, Name, Name, RestMotion(), FTiming());
		return;
	}
	Reading.Push(Node);
	if (const UAnimGraphNode_LayeredBoneBlend* Layered = Cast<UAnimGraphNode_LayeredBoneBlend>(Node))
	{
		const FAnimNode_LayeredBoneBlend& Its = Layered->Node;
		TArray<FPerBoneBlendWeight> Weights;
		USkeleton* Skeleton = const_cast<USkeleton*>(Mesh->GetSkeleton());
		if (Skeleton && Its.BlendMode == ELayeredBoneBlendMode::BlendMask)
		{
			TArray<UBlendProfile*> Masks;
			for (const TObjectPtr<UBlendProfile>& One : Its.BlendMasks) Masks.Add(One.Get());
			FAnimationRuntime::CreateMaskWeights(Weights, Masks, Skeleton);
		}
		else if (Skeleton)
		{
			FAnimationRuntime::CreateMaskWeights(Weights, Its.LayerSetup, Skeleton);
		}
		const int32 Poses = PosesOf(Node).Num() - 1;
		TArray<TArray<float>> Masks;
		TArray<FAlpha> Alphas;
		const TArray<float> Whole = Within;
		for (int32 i = 0; i < Poses; i++)
		{
			Masks.Add(SharesOf(Weights, i));
			Alphas.AddDefaulted_GetRef().Is = Value(Node, FString::Printf(TEXT("BlendWeights_%d"), i));
			for (int32 b = 0; b < Within.Num() && !Alphas[i].Varies(); b++)
			{
				Within[b] *= 1 - Masks[i][b] * float(FMath::Clamp(Alphas[i].Is.Is, 0.0, 1.0));
			}
		}
		const UEdGraphPin* Base = InputOf(Node, TEXT("BasePose"));
		Stack(Base, Below);
		Within = Whole;
		const UAnimGraphNode_Base* Lower = Peel(Base, false);
		for (int32 i = 0; i < Poses; i++)
		{
			Blend(InputOf(Node, *FString::Printf(TEXT("BlendPoses_%d"), i)), Lower, Masks[i], Alphas[i], Its.bMeshSpaceRotationBlend || Its.bRootSpaceRotationBlend, Node);
		}
	}
	else if (Node->IsA<UAnimGraphNode_TwoWayBlend>())
	{
		const FAlpha Alpha = AlphaOf(Node);
		const UEdGraphPin* A = InputOf(Node, TEXT("A"));
		const UEdGraphPin* B = InputOf(Node, TEXT("B"));
		TArray<float> Whole;
		Whole.Init(1, Into.Bones.Num());
		if (!Alpha.Varies() && Alpha.Is.Is >= 1)
		{
			Stack(B, Below);
		}
		else
		{
			const int32 Under = Into.Layers.Num();
			Stack(A, Below);
			AddBase();
			const int32 Over = Into.Layers.Num();
			Blend(B, Peel(A, false), Whole, Alpha, false, Node);
			Wait(Node, Under, Over, Alpha.Varies());
		}
	}
	else if (const TCHAR* Base = BaseOf(Node))
	{
		const bool bOffset = Node->IsA<UAnimGraphNode_RotationOffsetBlendSpace>();
		Stack(InputOf(Node, Base), Below);
		const TGuardValue<bool> Adds(bAdds, true);
		if (const UAnimGraphNode_Base* Differences = bOffset ? Node : Peel(InputOf(Node, TEXT("Additive")), true))
		{
			Add(Differences, Node->IsA<UAnimGraphNode_ApplyAdditive>() ? EBlending::AdditiveOnParent : EBlending::AdditiveOnMesh, Node);
		}
	}
	else
	{
		Source(Node, Below);
	}
	Reading.Pop();
}

// Puts a pose over Below's, on some bones or by a part
void FPurrAnimReader::Blend(const UEdGraphPin* Pose, const UAnimGraphNode_Base* Below, const TArray<float>& Mask, const FAlpha& Weight, bool bOnMesh, const UEdGraphNode* At)
{
	const float Is = Weight.Varies() ? 1.f : float(FMath::Clamp(Weight.Is.Is, 0.0, 1.0));
	if (Weight.Is.bFailed || Is <= 0)
	{
		return;
	}
	AddBase();
	const int32 First = Into.Layers.Num(), Slots = Into.Slots.Num();
	{
		TArray<float> Its = Within;
		bool bPart = Weight.Varies();
		for (int32 b = 0; b < Its.Num(); b++)
		{
			const float Part = Mask[b] * Is;
			Its[b] *= Part;
			bPart |= Part > 0 && Part < 1;
		}
		const TGuardValue<TArray<float>> Inside(Within, Its);
		const TGuardValue<bool> Parts(bParts, bParts || bPart);
		Stack(Pose, Below);
	}
	if (Weight.Varies() && Into.Slots.Num() > Slots)
	{
		Warn(At, TEXT("A montage in the Slot this blends in shows whole, whatever the weight's variable is. Give the Slot its bones with a Blend Weight of 1, and play a montage there when it's to show."));
	}
	for (int32 i = First; i < Into.Layers.Num(); i++)
	{
		if (bOnMesh && Into.Layers[i].Blending == EBlending::Override)
		{
			Into.Layers[i].Blending = EBlending::OverrideOnMesh;
		}
	}
	Weigh(First, Mask, Weight, At);
}

// Puts differences on what's there
void FPurrAnimReader::Add(const UAnimGraphNode_Base* Differences, EBlending Blending, const UAnimGraphNode_Base* By)
{
	const FAlpha Alpha = AlphaOf(By);
	if (Alpha.Is.bFailed || (!Alpha.Varies() && Alpha.Is.Is <= 0))
	{
		return;
	}
	AddBase();
	const int32 First = Into.Layers.Num();
	if (!IsPlayer(Differences) && !IsMachine(Differences))
	{
		Fail(Differences, TEXT("The match adds a sequence, a blend space, or a state machine or Blend Poses of those to a pose. Add this one's poses one by one, with an Apply Additive each."));
		return;
	}
	Source(Differences, nullptr);
	for (int32 i = First; i < Into.Layers.Num(); i++)
	{
		Into.Layers[i].Blending = Blending;
	}
	TArray<float> Whole;
	Whole.Init(1, Into.Bones.Num());
	Weigh(First, Whole, Alpha, By);
}

// What the two poses of a Blend do while they don't show: they wait, or start over, or go on
void FPurrAnimReader::Wait(const UAnimGraphNode_Base* Node, int32 Under, int32 Over, bool bVaries)
{
	const bool bTicks = HasBool(Node, TEXT("bAlwaysUpdateChildren")), bResets = HasBool(Node, TEXT("bResetChildOnActivation"));
	for (int32 i = Under; i < Into.Layers.Num(); i++)
	{
		Into.Layers[i].bStartsOver |= bResets;
		Into.Layers[i].bTicks |= bTicks && i >= Over;
	}
	if (!bVaries || bTicks || Under >= Over || Over >= Into.Layers.Num())
	{
		return;
	}
	FPurrAnimGraph::FLayer& First = Into.Layers[Over];
	if (First.Weight >= 1 && First.Shares.IsEmpty() && (First.Blending == EBlending::Override || First.Blending == EBlending::OverrideOnMesh))
	{
		First.Hides = Under;
	}
}

// What's left is gone back to where it was, as what doesn't show waits. A state machine in its place starts over
void FPurrAnimReader::Keep(const FPlace& Place, const UAnimGraphNode_Base* Node, bool bResets)
{
	const bool bStates = Node && Node->IsA<UAnimGraphNode_StateMachineBase>();
	if (Place.State != INDEX_NONE)
	{
		Into.States[Place.State].bWaits |= !bResets;
	}
	else if (Place.Machine != INDEX_NONE)
	{
		Into.Machines[Place.Machine].bWaits = !bResets && !bStates;
	}
	if (bStates && !bResets && !HasBool(Node, TEXT("bReinitializeOnBecomingRelevant")))
	{
		Warn(Node, TEXT("The match starts this state machine over each time what it's in shows it, and its Reinitialize on Becoming Relevant is off. Turn it on, so that the editor shows the same, or put the state machine in the AnimGraph itself."));
	}
}

// Whether what a layer shows comes and goes: it has a state that shows what's under it
bool FPurrAnimReader::IsBlankSomewhere(int32 Machine) const
{
	return Into.States.ContainsByPredicate([this, Machine](const FPurrAnimGraph::FState& State)
	{
		int32 In = State.Machine;
		while (In != INDEX_NONE && In != Machine)
		{
			In = Into.Machines[In].Parent;
		}
		return In == Machine && State.Motion == INDEX_NONE;
	});
}

// The layers from First on were put there one over the other, and go over what was there by a mask and a weight. Each
// covers what's under it by its own share, so theirs are made such that together they show what they'd show blended last
void FPurrAnimReader::Weigh(int32 First, const TArray<float>& Mask, const FAlpha& Weight, const UEdGraphNode* At)
{
	const int32 Count = Into.Layers.Num() - First;
	const double Is = Weight.Varies() ? 1 : FMath::Clamp(Weight.Is.Is, 0.0, 1.0);
	if (Count == 0 || Weight.Is.bFailed)
	{
		return;
	}
	TArray<TArray<float>> Shares;
	Shares.SetNum(Count);
	bool bCan = true;
	for (int32 b = 0; b < Into.Bones.Num(); b++)
	{
		const double Part = Mask[b] * Is;
		const bool bWhole = Part >= 1 && !Weight.Varies();
		double Showed = 1, Shows = 1; // What the layers over it leave of it, alone and with their new shares
		bool bKnown = true;
		for (int32 i = Count - 1; i >= 0; i--)
		{
			const FPurrAnimGraph::FLayer& Layer = Into.Layers[First + i];
			const double Its = (Layer.Shares.Num() ? Layer.Shares[b] : 1) * Layer.Weight;
			double New = 0;
			if (Part > 0 && Its > 0 && Showed > 0)
			{
				bCan &= bKnown;
				New = bWhole ? Its : Part * Its * Showed / Shows;
			}
			Shares[i].Add(float(New));
			if (!bWhole && New > 0 && (Layer.Blending == EBlending::Override || Layer.Blending == EBlending::OverrideOnMesh))
			{
				const bool bComes = Layer.WeightParameter != INDEX_NONE || IsBlankSomewhere(Layer.Synced == INDEX_NONE ? Layer.Machine : Into.Layers[Layer.Synced].Machine);
				Showed *= bComes ? 1 : 1 - Its;
				Shows *= 1 - New;
				bKnown &= !bComes && (!Weight.Varies() || Its >= 1);
			}
		}
	}
	for (int32 i = 0; i < Count; i++)
	{
		FPurrAnimGraph::FLayer& Layer = Into.Layers[First + i];
		Layer.Shares = Shares[i];
		Layer.Weight = 1;
		if (!Layer.Shares.ContainsByPredicate([&Layer](float One) { return One != Layer.Shares[0]; })) // The same on every bone is the layer's own
		{
			Layer.Weight = Layer.Shares[0];
			Layer.Shares.Empty();
		}
		if (!Weight.Varies() || (Layer.Shares.IsEmpty() && Layer.Weight <= 0))
		{
			continue;
		}
		bCan &= Layer.WeightParameter == INDEX_NONE && (!Weight.Fades || Layer.Synced == INDEX_NONE);
		if (Weight.Fades && Layer.Synced == INDEX_NONE)
		{
			Gate(First + i, Weight);
		}
		else if (!Weight.Fades)
		{
			Layer.WeightParameter = Weight.Is.Parameter;
		}
	}
	if (!bCan)
	{
		Fail(At, TEXT("This blends a pose that is itself several blended by a part, and the match blends one with another at a time. Give its bones all of it or none, with a Blend Depth of 0 or 1 and a weight of 1, or blend its poses one by one here."));
	}
}

// A layer that a bool fades in and out: a state with nothing beside its own machine
void FPurrAnimReader::Gate(int32 Index, const FAlpha& When)
{
	const FInputAlphaBoolBlend* By = Setting<FInputAlphaBoolBlend>(When.Fades, TEXT("AlphaBoolBlend"));
	const int32 Inner = Into.Layers[Index].Machine, Outer = Into.Machines.AddDefaulted();
	Into.Machines[Inner].Parent = Outer;
	Into.Layers[Index].Machine = Outer;
	if (const UAnimGraphNode_Base* const* Its = LayerOf.FindKey(Index))
	{
		const UAnimGraphNode_Base* Node = *Its;
		const bool bResets = HasBool(When.Fades, TEXT("bResetChildOnActivation"));
		FPlace Place;
		Place.Machine = Inner;
		Keep(Place, Node, bResets);
		for (FPurrAnimGraph::FState& State : Into.States)
		{
			State.bWaits |= State.Machine == Inner && !IsMachine(Node) && !bResets;
		}
		LayerOf.Remove(Node); // Where the same pose is shown again, nothing fades it
	}
	if (HasBool(When.Fades, TEXT("bAlwaysUpdateChildren")))
	{
		Warn(When.Fades, TEXT("What a bool fades in waits in a match while it's out, and this has Always Update Children. Turn that off, so that the editor shows the same, or give the Alpha a float."));
	}
	FTransition On, Off;
	FPurrAnimGraph::FCondition Is;
	Is.Parameter = When.Is.Parameter;
	On.When = { Is };
	Is.Mode = EMode::IfNot;
	Off.When = { Is };
	On.To.Machine = Inner;
	On.Duration = By ? By->BlendInTime : 0;
	Off.Duration = By ? By->BlendOutTime : 0;
	On.Ease = Off.Ease = By ? Ease(By->BlendOption, By->CustomCurve) : INDEX_NONE;
	On.Takes = Off.Takes = FPurrAnimGraph::ETakes::Whole;
	On.bStops = Off.bStops = true;
	Off.To.State = AddState(Outer, TEXT("Off"), Into.Layers[Index].Name, INDEX_NONE, FTiming());
	Into.States[Off.To.State].Out.Add(On);
	Leave(On.To, { Off });
	On.Duration = 0;
	Into.Machines[Outer].Entries.Add(On);
}

FPurrAnimReader::FAlpha FPurrAnimReader::AlphaOf(const UAnimGraphNode_Base* Node)
{
	FAlpha Out;
	const int32 Type = int32(Value(Node, TEXT("AlphaInputType")).Is);
	if (Type == int32(EAnimAlphaInputType::Curve))
	{
		Fail(Node, TEXT("The match doesn't have the curves of an animation. Give the Alpha a variable that simulated code sets, or a bool."));
		Out.Is.bFailed = true;
		return Out;
	}
	if (Type == int32(EAnimAlphaInputType::Bool))
	{
		Out.Is = Value(Node, TEXT("bAlphaBoolEnabled"));
		Out.Fades = Out.Varies() ? Node : nullptr;
		return Out;
	}
	Out.Is = Value(Node, TEXT("Alpha"));
	const FInputScaleBias* Scale = Setting<FInputScaleBias>(Node, TEXT("AlphaScaleBias"));
	const FInputScaleBiasClamp* Clamp = Setting<FInputScaleBiasClamp>(Node, TEXT("AlphaScaleBiasClamp"));
	const bool bScales = (Scale && (Scale->Scale != 1 || Scale->Bias != 0))
		|| (Clamp && (Clamp->bMapRange || Clamp->bClampResult || Clamp->bInterpResult || Clamp->Scale != 1 || Clamp->Bias != 0));
	if (bScales && Out.Varies() && !Out.Is.bFailed)
	{
		Fail(Node, TEXT("The match takes the Alpha's variable as it is, from 0 to 1. Leave its scale, bias, range and interpolation as they come, and set the variable to what's wanted in simulated code: SetFloat's damp time interpolates."));
		Out.Is.bFailed = true;
	}
	else if (bScales)
	{
		const float As = Clamp ? Clamp->ApplyTo(float(Out.Is.Is), 0) : float(Out.Is.Is);
		Out.Is.Is = Scale ? Scale->ApplyTo(As) : As;
	}
	return Out;
}

// The part of a Layered Blend's pose each bone takes
TArray<float> FPurrAnimReader::SharesOf(const TArray<FPerBoneBlendWeight>& Weights, int32 Index) const
{
	TArray<float> Out;
	USkeleton* Skeleton = const_cast<USkeleton*>(Mesh->GetSkeleton());
	Out.Init(0, Into.Bones.Num());
	const int32 Its = Mesh->GetRefSkeleton().GetNum();
	for (int32 b = 1; b < Out.Num(); b++)
	{
		const int32 On = b <= Its && Skeleton ? Skeleton->GetSkeletonBoneIndexFromMeshBoneIndex(Mesh, b - 1) : INDEX_NONE;
		Out[b] = !Weights.IsValidIndex(On) ? Out[Into.Bones[b].Parent] // A socket, or a bone the skeleton hasn't: with what it's on
			: Weights[On].SourceIndex == Index ? Weights[On].BlendWeight : 0;
	}
	Out[0] = Out.Num() > 1 ? Out[1] : 0;
	return Out;
}

// The pose that the states of a machine show, or put differences on, where it's one that others show too
const UEdGraphPin* FPurrAnimReader::PoseUnder(const UAnimGraphNode_Base* Node, const UAnimGraphNode_Base* Below)
{
	TArray<const UEdGraphPin*> Poses;
	if (const UAnimGraphNode_StateMachineBase* Machine = Cast<UAnimGraphNode_StateMachineBase>(Node))
	{
		for (const UEdGraphNode* One : Machine->EditorStateMachineGraph ? Machine->EditorStateMachineGraph->Nodes : TArray<TObjectPtr<UEdGraphNode>>())
		{
			const UAnimStateNode* State = Cast<UAnimStateNode>(One);
			if (State && State->BoundGraph)
			{
				Poses.Add(State->GetPoseSinkPinInsideState());
			}
		}
	}
	else
	{
		Poses = PosesOf(Node);
	}
	TArray<TPair<const UAnimGraphNode_Base*, const UEdGraphPin*>> Found;
	TMap<const UAnimGraphNode_Base*, int32> Times;
	for (const UEdGraphPin* Pose : Poses)
	{
		bool bCached = false;
		const UAnimGraphNode_Base* Its = Peel(Pose, false, &bCached);
		while (Its && BaseOf(Its))
		{
			Pose = InputOf(Its, BaseOf(Its));
			Its = Peel(Pose, false, &bCached);
		}
		if (Its && Its == Below)
		{
			return nullptr; // There already
		}
		if (Its && bCached && !Reading.Contains(Its))
		{
			Found.Emplace(Its, Pose);
			Times.FindOrAdd(Its)++;
		}
	}
	const UEdGraphPin* Out = nullptr;
	int32 Most = 0;
	for (const TPair<const UAnimGraphNode_Base*, const UEdGraphPin*>& One : Found)
	{
		if (Times[One.Key] > Most)
		{
			Most = Times[One.Key];
			Out = One.Value;
		}
	}
	return Out;
}

// A layer of its own for a player, a machine or a choice of poses
void FPurrAnimReader::Source(const UAnimGraphNode_Base* Node, const UAnimGraphNode_Base* Below)
{
	const int32* Known = LayerOf.Find(Node);
	if (const UEdGraphPin* Pose = Known ? UnderOf.FindRef(Node) : IsMachine(Node) && !bAdds && !bParts ? PoseUnder(Node, Below) : nullptr)
	{
		Stack(Pose, Below);
		Below = Peel(Pose, false);
		UnderOf.Add(Node, Pose);
	}
	if (Known) // It plays there already, and here is the same
	{
		const int32 Of = LayerOf[Node];
		const int32 Again = Into.Layers.AddDefaulted();
		Into.Layers[Again].Name = Unique(Into.Layers[Of].Name);
		Into.Layers[Again].Machine = Into.Layers[Of].Machine;
		Into.Layers[Again].Synced = Of;
		return;
	}
	const FString Name = Unique(NameOf(Node));
	const int32 Layer = AddLayer(Name);
	LayerOf.Add(Node, Layer);
	FillMachine(Into.Layers[Layer].Machine, Node, Name, Below);
	if (const int32* Steps = Setting<int32>(Node, TEXT("MaxTransitionsPerFrame")))
	{
		Into.Layers[Layer].Steps = *Steps;
		Into.Layers[Layer].bJumps = HasBool(Node, TEXT("bSkipFirstUpdateTransition"));
		Into.Layers[Layer].bStartsOver = HasBool(Node, TEXT("bReinitializeOnBecomingRelevant"));
	}
}

// ---- Machines and states

void FPurrAnimReader::FillMachine(int32 Machine, const UAnimGraphNode_Base* Node, const FString& On, const UAnimGraphNode_Base* Below)
{
	const TGuardValue<bool> Inside(bInState, true);
	if (const UAnimGraphNode_StateMachineBase* States = Cast<UAnimGraphNode_StateMachineBase>(Node))
	{
		FillStates(Machine, States, On, Below);
	}
	else if (IsMachine(Node))
	{
		FillWays(Machine, Node, On, Below);
	}
	else
	{
		FTiming How;
		const int32 Its = Motion(Node, How);
		AddState(Machine, NameOf(Node), On, Its, How);
	}
	if (Into.Machines[Machine].Default == INDEX_NONE) // One with no state shows nothing
	{
		AddState(Machine, TEXT("Entry"), On, INDEX_NONE, FTiming());
	}
}

// A state for a pose, or a machine in its place
FPlace FPurrAnimReader::Fill(int32 Machine, const FString& Name, const FString& On, const UEdGraphPin* Pose, const UAnimGraphNode_Base* Below, const UEdGraphNode* At)
{
	FPlace Out;
	const UAnimGraphNode_Base* Node = Peel(Pose, true);
	if (Node && Reading.Contains(Node) && Node != Below)
	{
		Fail(At, TEXT("This pose is made of itself, through a cached pose."));
		Node = Below;
	}
	if (Node == Below || (!Node && bAdds))
	{
		Out.State = AddState(Machine, Name, On, INDEX_NONE, FTiming());
		return Out;
	}
	if (!Node)
	{
		Out.State = AddState(Machine, Name, On, RestMotion(), FTiming());
		return Out;
	}
	Reading.Push(Node);
	if (IsMachine(Node))
	{
		Out.Machine = Into.Machines.AddDefaulted();
		Into.Machines[Out.Machine].Parent = Machine;
		FillMachine(Out.Machine, Node, On + TEXT(".") + Name, Below);
		if (Into.Machines[Machine].Default == INDEX_NONE)
		{
			Into.Machines[Machine].Default = Into.Machines[Out.Machine].Default;
		}
	}
	else if (const TCHAR* Base = BaseOf(Node))
	{
		const bool bOffset = Node->IsA<UAnimGraphNode_RotationOffsetBlendSpace>();
		const FAlpha Alpha = AlphaOf(Node);
		const FString MoveOut = TEXT("Move it out into the AnimGraph, after the state machine.");
		if (!Alpha.Is.bFailed && (Alpha.Varies() || Alpha.Is.Is < 1))
		{
			Fail(Node, TEXT("In a state, what's added to a pose is added whole, and this has an Alpha. ") + MoveOut);
		}
		Out = Fill(Machine, Name, On, InputOf(Node, Base), Below, At);
		if (Out.Machine != INDEX_NONE || Into.States[Out.State].Added != INDEX_NONE || bAdds)
		{
			Fail(Node, TEXT("In a state, the match adds one animation to one pose, and this adds to more. ") + MoveOut);
		}
		else
		{
			const TGuardValue<bool> Adds(bAdds, true);
			const UAnimGraphNode_Base* Differences = bOffset ? Node : Peel(InputOf(Node, TEXT("Additive")), true);
			FTiming How;
			const int32 Added = Differences ? Motion(Differences, How) : INDEX_NONE;
			FPurrAnimGraph::FState& State = Into.States[Out.State];
			State.bAddedOnMesh = !Node->IsA<UAnimGraphNode_ApplyAdditive>();
			State.Added = Added;
			if (State.Motion == INDEX_NONE) // It's timed by what it adds, which goes on the pose under the layer
			{
				State.Speed = How.Speed;
				State.Start = How.Start;
				State.SpeedParameter = How.SpeedParameter;
				State.TimeParameter = How.TimeParameter;
				State.TimeScale = How.TimeScale;
				State.Group = How.Group;
				State.Leads = How.Leads;
				State.bJoinsLate = How.bJoinsLate;
				State.Way = How.Way;
				State.StartsFrom = How.StartsFrom;
				State.bWaits |= How.bWaits;
			}
			else if (How.SpeedParameter != INDEX_NONE || How.TimeParameter != INDEX_NONE || How.Start != 0 || (State.SpeedParameter != INDEX_NONE && How.Speed != State.Speed))
			{
				Fail(Node, TEXT("In a state, what's added plays from its start at a rate that's a number, as the state's own animation does. ") + MoveOut);
			}
			else if (Added != INDEX_NONE && State.Speed != 0)
			{
				State.Added = Rated(Added, How.Speed / State.Speed);
			}
		}
	}
	else if (Node->IsA<UAnimGraphNode_LayeredBoneBlend>())
	{
		Fail(Node, TEXT("The match blends by bone in the AnimGraph, and not inside a state. Move it out, after the state machine: a state that isn't to show it can set its Blend Weight's variable to 0."));
		Out.State = AddState(Machine, Name, On, INDEX_NONE, FTiming());
	}
	else
	{
		FTiming How;
		const int32 Its = Motion(Node, How);
		Out.State = AddState(Machine, Name, On, Its, How);
	}
	Reading.Pop();
	return Out;
}

void FPurrAnimReader::Hear(const FPlace& Place, const FAnimNotifyEvent& Event, bool bEntered, const UEdGraphNode* Node)
{
	if (Event.NotifyName.IsNone())
	{
		return;
	}
	if (Place.State == INDEX_NONE)
	{
		Unsent(Event, Node);
		return;
	}
	FPurrAnimGraph::FNotify Is;
	Is.State = Place.State;
	Is.bEntered = bEntered;
	Is.Name = Event.NotifyName;
	Into.Notifies.Add(Is);
}

void FPurrAnimReader::Unsent(const FAnimNotifyEvent& Event, const UEdGraphNode* Node)
{
	if (!Event.NotifyName.IsNone())
	{
		Into.Unsent.Add({ Event.NotifyName, Node });
	}
}

void FPurrAnimReader::FillStates(int32 Machine, const UAnimGraphNode_StateMachineBase* Node, const FString& On, const UAnimGraphNode_Base* Below)
{
	const UAnimationStateMachineGraph* Graph = Node->EditorStateMachineGraph;
	if (!Graph)
	{
		return;
	}
	TMap<const UAnimStateNodeBase*, FPlace> Its;
	TArray<const UAnimStateNode*> States;
	TArray<const UAnimStateAliasNode*> Aliases;
	for (const UEdGraphNode* One : Graph->Nodes)
	{
		if (const UAnimStateAliasNode* Alias = Cast<UAnimStateAliasNode>(One))
		{
			Aliases.Add(Alias);
		}
		const UAnimStateNode* State = Cast<UAnimStateNode>(One);
		if (!State || !State->BoundGraph)
		{
			continue;
		}
		States.Add(State);
		Met.Add(State->GetPoseSinkPinInsideState()->GetOwningNode());
		const FPlace Place = Fill(Machine, State->GetStateName(), On, State->GetPoseSinkPinInsideState(), Below, State);
		Its.Add(State, Place);
		(Place.State != INDEX_NONE ? Into.States[Place.State].bStartsOver : Into.Machines[Place.Machine].bStartsOver) = State->bAlwaysResetOnEntry;
		Hear(Place, State->StateEntered, true, State);
		Hear(Place, State->StateLeft, false, State);
		Unsent(State->StateFullyBlended, State);
	}
	const TGuardValue<TMap<const UAnimStateNodeBase*, FPlace>*> Inside(Places, &Its);
	TMap<const UAnimStateNodeBase*, TArray<FTransition>> Outs;
	for (const UAnimStateNode* State : States)
	{
		TArray<UAnimStateTransitionNode*> Ways;
		State->GetTransitionList(Ways);
		for (const UAnimStateAliasNode* Alias : Aliases)
		{
			if (Alias->bGlobalAlias || Alias->GetAliasedStates().Contains(const_cast<UAnimStateNode*>(State)))
			{
				TArray<UAnimStateTransitionNode*> More;
				Alias->GetTransitionList(More);
				Ways.Append(More);
			}
		}
		Ways.StableSort([](const UAnimStateTransitionNode& A, const UAnimStateTransitionNode& B) { return A.PriorityOrder < B.PriorityOrder; });
		TArray<FTransition>& Out = Outs.Add(State);
		TSet<const UObject*> Seen;
		for (const UAnimStateTransitionNode* One : Ways)
		{
			Follow(One, State, { FClause() }, Seen, Out);
		}
	}
	for (const UAnimStateNode* State : States)
	{
		Leave(Its[State], Outs[State]);
	}
	// Where it begins, which a conduit may choose
	const UEdGraphNode* First = Graph->EntryNode ? Graph->EntryNode->GetOutputNode() : nullptr;
	const bool bSkips = HasBool(Node, TEXT("bSkipFirstUpdateTransition"));
	if (const UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(First))
	{
		TArray<UAnimStateTransitionNode*> Ways;
		Conduit->GetTransitionList(Ways, true);
		TArray<FTransition> Chosen;
		TSet<const UObject*> Seen = { Conduit };
		for (const UAnimStateTransitionNode* One : Ways)
		{
			Follow(One, nullptr, RuleIn(Conduit->BoundGraph), Seen, Chosen);
		}
		Into.Machines[Machine].Entries.Append(Chosen);
	}
	else if (const FPlace* Place = Its.Find(Cast<UAnimStateNodeBase>(First)))
	{
		Begin(Machine, *Place, Outs[Cast<UAnimStateNodeBase>(First)], bSkips);
	}
	else if (States.Num())
	{
		Fail(Node, TEXT("The state machine begins at no state. Draw a wire from its Entry to one."));
	}
}

// Where a machine begins, and the ways out it takes before anything of it shows
void FPurrAnimReader::Begin(int32 Machine, const FPlace& At, const TArray<FTransition>& Out, bool bSkips)
{
	FPurrAnimGraph::FMachine& Its = Into.Machines[Machine];
	for (const FTransition& One : bSkips ? Out : TArray<FTransition>())
	{
		if (!One.When.ContainsByPredicate([](const FPurrAnimGraph::FCondition& Is) { return Is.Of != EMeasure::Parameter; }))
		{
			Its.Entries.Add(One);
		}
	}
	if (At.Machine != INDEX_NONE)
	{
		FTransition In;
		In.To = At;
		Its.Entries.Add(In);
		Its.Default = Into.Machines[At.Machine].Default;
	}
	else
	{
		Its.Default = At.State;
	}
}

void FPurrAnimReader::Leave(const FPlace& From, const TArray<FTransition>& By)
{
	if (From.State != INDEX_NONE)
	{
		Into.States[From.State].Out.Insert(By, 0);
		return;
	}
	for (FPurrAnimGraph::FState& State : Into.States) // From wherever in the machine it is
	{
		int32 In = State.Machine;
		while (In != INDEX_NONE && In != From.Machine)
		{
			In = Into.Machines[In].Parent;
		}
		if (In == From.Machine)
		{
			State.Out.Insert(By, 0);
		}
	}
}

FPurrAnimReader::FClauses FPurrAnimReader::RuleOf(const UAnimStateTransitionNode* By, const UAnimStateNodeBase* From)
{
	const TGuardValue<const UAnimStateNodeBase*> Its(Asking, From);
	const TGuardValue<const UAnimStateTransitionNode*> Of(Way, By);
	if (!By->bAutomaticRuleBasedOnSequencePlayerInState)
	{
		return RuleIn(By->BoundGraph);
	}
	if (Unasked(From)) // It has nothing to end
	{
		return {};
	}
	FPurrAnimGraph::FCondition Is;
	Is.Of = EMeasure::Ending;
	Is.Mode = EMode::LessOrEqual;
	const bool bToConduit = Cast<UAnimStateConduitNode>(By->GetNextState()) != nullptr; // Whose own Duration isn't one
	Is.Threshold = By->AutomaticRuleTriggerTime >= 0 ? By->AutomaticRuleTriggerTime : bToConduit ? 0 : By->CrossfadeDuration;
	return { FClause{ Is } };
}

// A transition, or each of those of the conduit it goes to
void FPurrAnimReader::Follow(const UAnimStateTransitionNode* By, const UAnimStateNodeBase* From, const FClauses& So, TSet<const UObject*>& Seen, TArray<FTransition>& Out)
{
	const bool bEnds = By->bAutomaticRuleBasedOnSequencePlayerInState;
	if (By->bDisabled || (bEnds && Seen.Num())) // A conduit plays nothing that could end
	{
		return;
	}
	if (By->LogicType == ETransitionLogicType::TLT_Custom)
	{
		Fail(By, TEXT("The match blends from a state to the next by a time and a curve. Set this transition's Blend Logic to Standard Blend, and pick its Mode."));
	}
#if !UE_VERSION_OLDER_THAN(5, 7, 0)
	if (By->MinTimeBeforeReentry >= 0)
	{
		Fail(By, TEXT("The match doesn't have a transition's Min Time Before Re-entry. Set it to -1, and count the time in simulated code: a bool it sets for the rule to use says when."));
	}
#endif
	Met.AddUnique(By);
	if (By->BlendProfileWrapper.GetBlendProfile())
	{
		Warn(By, TEXT("The match blends every bone in the transition's Duration, and leaves its Blend Profile out. Clear it, so that the editor shows the same."));
	}
	Unsent(By->TransitionStart, By);
	Unsent(By->TransitionEnd, By);
	Unsent(By->TransitionInterrupt, By);
	FClauses When = And(So, RuleOf(By, From), By);
	const UAnimStateNodeBase* To = By->GetNextState();
	if (const UAnimStateAliasNode* Alias = Cast<UAnimStateAliasNode>(To))
	{
		To = Alias->GetAliasedState();
	}
	if (const UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(To))
	{
		if (Seen.Contains(Conduit))
		{
			return;
		}
		Seen.Add(Conduit);
		{
			const TGuardValue<const UAnimStateNodeBase*> Its(Asking, From);
			When = And(When, RuleIn(Conduit->BoundGraph), Conduit);
		}
		TArray<UAnimStateTransitionNode*> Ways;
		Conduit->GetTransitionList(Ways, true);
		for (const UAnimStateTransitionNode* One : Ways)
		{
			Follow(One, From, When, Seen, Out);
		}
		Seen.Remove(Conduit);
		return;
	}
	const FPlace* Place = Places->Find(To);
	if (!Place)
	{
		return;
	}
	// One to the state it's from is taken only where it says so, which an Unreal without the setting never does. It begins
	// the state again where that resets as it's entered
	const FBoolProperty* Again = To == From ? FindFProperty<FBoolProperty>(UAnimStateTransitionNode::StaticClass(), TEXT("bAllowInertializationForSelfTransitions")) : nullptr;
	const bool bAgain = Again && Again->GetPropertyValue_InContainer(By);
	const bool bResets = bAgain && CastChecked<UAnimStateNode>(To)->bAlwaysResetOnEntry;
	if (To == From && !bResets && Place->Machine != INDEX_NONE) // What's in it goes on
	{
		return;
	}
	for (const FClause& One : When)
	{
		FTransition& Is = Out.AddDefaulted_GetRef();
		Is.To = *Place;
		Is.When = One;
		Is.Duration = By->CrossfadeDuration;
		const bool bInert = By->LogicType == ETransitionLogicType::TLT_Inertialization || bResets;
		Is.bAgain = bAgain;
		Is.Ease = Ease(bInert ? EAlphaBlendOption::HermiteCubic : By->BlendMode, By->CustomBlendCurve);
		Is.Takes = bInert ? FPurrAnimGraph::ETakes::Whole : By->BlendMode == EAlphaBlendOption::HermiteCubic ? FPurrAnimGraph::ETakes::Cubic : FPurrAnimGraph::ETakes::Part;
		Is.bEarly = bEnds && !bInert;
	}
}

// The poses a Blend Poses by Bool, Int or Enum chooses from, and when it's each
bool FPurrAnimReader::WaysOf(const UAnimGraphNode_Base* Node, TArray<FWay>& Out)
{
	TArray<const UEdGraphPin*> Poses;
	for (int32 i = 0; const UEdGraphPin* One = InputOf(Node, *FString::Printf(TEXT("BlendPose_%d"), i)); i++)
	{
		Poses.Add(One);
	}
	const bool bBool = Node->IsA<UAnimGraphNode_BlendListByBool>();
	const UAnimGraphNode_BlendListByEnum* Enums = Cast<UAnimGraphNode_BlendListByEnum>(Node);
	const FValue Is = Value(Node, bBool ? TEXT("bActiveValue") : Enums ? TEXT("ActiveEnumValue") : TEXT("ActiveChildIndex"));
	if (Is.bFailed || (!Is.IsNumber() && Is.Of != EMeasure::Parameter))
	{
		return false;
	}
	const FArrayProperty* Named = Enums ? FindFProperty<FArrayProperty>(UAnimGraphNode_BlendListByEnum::StaticClass(), TEXT("VisibleEnumEntries")) : nullptr;
	const TArray<FName> Entries = Named ? *Named->ContainerPtrToValuePtr<TArray<FName>>(Node) : TArray<FName>();
	const UEnum* Enum = Enums ? Enums->GetEnum() : nullptr;
	int32 Only = INDEX_NONE;
	const auto One = [&Is](EMode Mode, double With)
	{
		FPurrAnimGraph::FCondition Condition;
		Condition.Parameter = FMath::Max(Is.Parameter, 0);
		Condition.Mode = Mode;
		Condition.Threshold = With;
		return Condition;
	};
	for (int32 i = 0; i < Poses.Num(); i++)
	{
		FWay& Its = Out.AddDefaulted_GetRef();
		Its.Pose = Poses[i];
		Its.Duration = Value(Node, FString::Printf(TEXT("BlendTime_%d"), i)).Is;
		if (bBool)
		{
			Its.Name = i == 0 ? TEXT("True") : TEXT("False");
			Its.When = { One(i == 0 ? EMode::If : EMode::IfNot, 0) };
			Only = Is.IsNumber() && (Is.Is != 0) == (i == 0) ? i : Only;
		}
		else if (Enums)
		{
			const int64 Entry = i > 0 && Enum && Entries.IsValidIndex(i - 1) ? Enum->GetValueByName(Entries[i - 1]) : INDEX_NONE;
			Its.Name = i == 0 ? FString(TEXT("Default")) : Enum ? Enum->GetDisplayNameTextByValue(Entry).ToString() : FString::FromInt(i);
			if (i > 0)
			{
				Its.When = { One(EMode::Equals, double(Entry)) };
				Out[0].When.Add(One(EMode::NotEqual, double(Entry)));
				Only = Is.IsNumber() && Is.Is == double(Entry) ? i : Only;
			}
		}
		else // The first and the last are of what's beyond them too
		{
			Its.Name = FString::FromInt(i);
			Its.When = { One(i == 0 ? EMode::LessOrEqual : i == Poses.Num() - 1 ? EMode::GreaterOrEqual : EMode::Equals, i) };
			Only = Is.IsNumber() && FMath::Clamp(int32(Is.Is), 0, Poses.Num() - 1) == i ? i : Only;
		}
	}
	if (Is.IsNumber() && Out.Num()) // It's always the one
	{
		FWay Its = Out[FMath::Max(Only, 0)];
		Its.When.Empty();
		Out = { Its };
	}
	return Out.Num() > 0;
}

void FPurrAnimReader::FillWays(int32 Machine, const UAnimGraphNode_Base* Node, const FString& On, const UAnimGraphNode_Base* Below)
{
	TArray<FWay> Ways;
	if (!WaysOf(Node, Ways))
	{
		return;
	}
	const EAlphaBlendOption* Mode = Setting<EAlphaBlendOption>(Node, TEXT("BlendType"));
	const TObjectPtr<UCurveFloat>* Curve = Setting<TObjectPtr<UCurveFloat>>(Node, TEXT("CustomBlendCurve"));
	const int32 By = Mode ? Ease(*Mode, Curve ? Curve->Get() : nullptr) : INDEX_NONE;
	const TObjectPtr<UBlendProfile>* Profile = Setting<TObjectPtr<UBlendProfile>>(Node, TEXT("BlendProfile"));
	const TObjectPtr<UBlendProfile>* Other = HasBool(Node, TEXT("bUseSeperateBlendProfileForFalse")) ? Setting<TObjectPtr<UBlendProfile>>(Node, TEXT("BlendProfileForFalse")) : nullptr;
	if ((Profile && *Profile) || (Other && *Other))
	{
		Warn(Node, TEXT("The match blends every bone in the pose's Blend Time, and leaves its Blend Profile out. Clear it, so that the editor shows the same."));
	}
	const EBlendListChildUpdateMode* Children = Setting<EBlendListChildUpdateMode>(Node, TEXT("ChildUpateMode"));
	if (Children && *Children == EBlendListChildUpdateMode::AlwaysTickChildren)
	{
		Warn(Node, TEXT("The match plays the poses of a Blend Poses while they show, and this one's Child Update Mode ticks them all. Set it to Default, so that the editor shows the same."));
	}
	const EBlendListTransitionType* Kind = Setting<EBlendListTransitionType>(Node, TEXT("TransitionType"));
	const bool bInert = Kind && *Kind == EBlendListTransitionType::Inertialization;
	TArray<FTransition> To;
	for (const FWay& One : Ways)
	{
		FTransition& Is = To.AddDefaulted_GetRef();
		Is.To = Fill(Machine, One.Name, On, One.Pose, Below, Node);
		Keep(Is.To, Peel(One.Pose, false), Children && *Children == EBlendListChildUpdateMode::ResetChildOnActivate);
		Is.Takes = bInert ? FPurrAnimGraph::ETakes::Whole : FPurrAnimGraph::ETakes::Part;
		Is.bStops = !bInert;
		Is.When = One.When;
		Is.Duration = One.Duration;
		Is.Ease = By;
	}
	for (int32 i = 0; i < Ways.Num(); i++)
	{
		TArray<FTransition> Others = To;
		Others.RemoveAt(i);
		Leave(To[i].To, Others);
	}
	Into.Machines[Machine].Entries = To;
}

// ---- Motions

const UAnimationAsset* FPurrAnimReader::AssetOf(const UAnimGraphNode_Base* Node, const TCHAR* Setting)
{
	const UEdGraphPin* Pin = Setting ? InputOf(Node, Setting) : nullptr;
	if (Pin && Pin->LinkedTo.Num())
	{
		Fail(Node, TEXT("The match has the animations the Animation Blueprint names, and this one's comes from a wire. Pick it in the node, or give each a state."));
		return nullptr;
	}
	for (const UAnimBlueprint* One = Blueprint; One && One != Drawn; One = UAnimBlueprint::GetParentAnimBlueprint(One))
	{
		for (const FAnimParentNodeAssetOverride& Other : One->ParentAssetOverrides)
		{
			if (Other.ParentNodeGuid == Node->NodeGuid && Other.NewAsset)
			{
				return Other.NewAsset;
			}
		}
	}
	const UAnimationAsset* Out = Node->GetAnimationAsset();
	if (!Out && Pin)
	{
		Out = Cast<UAnimationAsset>(Pin->DefaultObject);
	}
	if (!Out && Setting)
	{
		Fail(Node, TEXT("It has no animation to play. Pick one in its Details."));
	}
	return Out;
}

int32 FPurrAnimReader::RestMotion()
{
	return ClipMotion(nullptr, false, nullptr);
}

int32 FPurrAnimReader::ClipMotion(const UAnimSequenceBase* Of, bool bLoop, const UEdGraphNode* At, int32 Frame, const FRound* Round)
{
	if (Of && Of->IsValidAdditive() != bAdds)
	{
		Fail(At, Of->GetName() + (bAdds ? TEXT(" isn't additive, and is added to a pose here. Set its Additive Anim Type, or play it as a pose of its own.")
			: TEXT(" is additive, how far a pose is moved and no pose itself. Add it to one with an Apply Additive, or an Apply Mesh Space Additive for a mesh space one.")));
	}
	FPurrAnimGraph::FClip Clip;
	Clip.Of = Of;
	Clip.bLoop = bLoop;
	Clip.bAdds = bAdds;
	Clip.Frame = Frame;
	const int32 Its = Into.Clips.AddUnique(Clip);
	const TArray<FVector2D> Marks = Of && Round && Frame == INDEX_NONE ? MarksOf(Of, *Round) : TArray<FVector2D>();
	const int32 By = Marks.Num() ? Rounds.AddUnique(*Round) : 0;
	const int32 Known = Into.Motions.IndexOfByPredicate([Its, By, &Marks](const FPurrAnimGraph::FMotion& One) { return One.Kind == EMotion::Clip && One.Clip == Its && One.Round == By && One.Marks == Marks; });
	if (Known != INDEX_NONE)
	{
		return Known;
	}
	FPurrAnimGraph::FMotion& New = Into.Motions.AddDefaulted_GetRef();
	New.Clip = Its;
	New.Marks = Marks;
	New.Round = By;
	return Into.Motions.Num() - 1;
}

int32 FPurrAnimReader::Rated(int32 Motion, double Rate)
{
	if (FMath::IsNearlyEqual(Rate, 1.0))
	{
		return Motion;
	}
	FPurrAnimGraph::FMotion New;
	New.Kind = EMotion::Blend1D;
	New.X = AsParameter(FValue());
	FPurrAnimGraph::FChild& Its = New.Children.AddDefaulted_GetRef();
	Its.Motion = Motion;
	Its.Rate = Rate;
	return Into.Motions.Add(New);
}

// Whether one of a blend's has markers, whose pace it goes at
bool FPurrAnimReader::LedBy(const TArray<FPurrAnimGraph::FChild>& Children) const
{
	return Children.ContainsByPredicate([this](const FPurrAnimGraph::FChild& One)
	{
		return One.Motion != INDEX_NONE && (Into.Motions[One.Motion].Marks.Num() || LedBy(Into.Motions[One.Motion].Children));
	});
}

// A pose inside a blend of poses
int32 FPurrAnimReader::Child(const UAnimGraphNode_Base* Parent, const UEdGraphPin* Pose, FPurrAnimGraph::FChild& Out, FTiming& Parents)
{
	const UAnimGraphNode_Base* Node = Peel(Pose, true);
	if (!Node)
	{
		return Out.Motion = RestMotion();
	}
	if (IsMachine(Node) || BaseOf(Node) || Node->IsA<UAnimGraphNode_LayeredBoneBlend>())
	{
		Fail(Parent, TEXT("A Blend inside a state, or one of many poses, blends sequences and blend spaces. Move it out into the AnimGraph, or give each pose a state."));
		return INDEX_NONE;
	}
	FTiming How;
	Out.Motion = Motion(Node, How);
	Out.Rate = How.Speed;
	Out.Start = How.Start;
	if (How.Group != INDEX_NONE)
	{
		if (Parents.Group != INDEX_NONE && Parents.Group != How.Group)
		{
			Fail(Parent, FString::Printf(TEXT("The animations of a Blend are kept in step with each other, and these are in two sync groups, %s and %s. Put them in one, or give each a state."),
				*Groups[Parents.Group].Name.ToString(), *Groups[How.Group].Name.ToString()));
		}
		Parents.Group = How.Group;
		Parents.Leads = How.Leads;
		Parents.bJoinsLate = How.bJoinsLate;
	}
	if (How.SpeedParameter != INDEX_NONE || How.TimeParameter != INDEX_NONE)
	{
		Fail(Node, TEXT("The animations of a Blend are kept in step with each other, so their rates are numbers. Give this one a state of its own to set its Play Rate or its time by a variable."));
	}
	return Out.Motion;
}

int32 FPurrAnimReader::BlendMotion(const UAnimGraphNode_Base* Node, FTiming& How)
{
	const UBlendSpace* Space = Cast<UBlendSpace>(AssetOf(Node, TEXT("BlendSpace")));
	if (!Space)
	{
		return INDEX_NONE;
	}
	const bool bFlat = Space->IsA<UBlendSpace1D>();
	const bool bLoop = Value(Node, TEXT("bLoop")).Is != 0;
	const FValue X = Value(Node, TEXT("X")), Y = bFlat ? FValue() : Value(Node, TEXT("Y"));
	const FValue Rate = Value(Node, TEXT("PlayRate")), Start = Value(Node, TEXT("StartPosition"));
	if (X.bFailed || Y.bFailed || Rate.bFailed || Start.bFailed)
	{
		return INDEX_NONE;
	}
	if (Node->IsA<UAnimGraphNode_BlendSpaceEvaluator>())
	{
		How.TimeParameter = AsParameter(Value(Node, TEXT("NormalizedTime")));
		How.Way = HasBool(Node, TEXT("bTeleportToNormalizedTime")) ? EWay::None : bLoop ? EWay::Forwards : EWay::Straight;
	}
	else
	{
		How.Speed = Rate.Varies() ? 1 : Rate.Is;
		How.SpeedParameter = Rate.Parameter;
		How.Start = Start.Is;
		if (Start.Varies())
		{
			Fail(Node, TEXT("The match starts an animation at a number. Set Start Position to one, or play it by its time with a Blend Space Evaluator."));
		}
	}
	const TArray<FBlendSample>& Samples = Space->GetBlendSamples();
	TArray<int32> Order, Of;
	for (int32 i = 0; i < Samples.Num(); i++)
	{
		if (Samples[i].Animation) Order.Add(i);
	}
	if (bFlat)
	{
		Order.StableSort([&Samples](int32 A, int32 B) { return Samples[A].SampleValue.X < Samples[B].SampleValue.X; });
	}
	if (Order.IsEmpty())
	{
		return RestMotion();
	}
	if (Space->InterpolationParam[0].InterpolationTime > 0 || (!bFlat && Space->InterpolationParam[1].InterpolationTime > 0) || Space->TargetWeightInterpolationSpeedPerSec > 0)
	{
		Warn(Node, FString::Printf(TEXT("The match goes where %s's %s says at once, without the asset's Smoothing Time and Weight Speed. Set those to 0, and smooth the variable in simulated code with SetFloat's damp time."), *Space->GetName(), *Space->GetBlendParameter(0).DisplayName));
	}
	else if (SmoothsBones(Space))
	{
		Warn(Node, FString::Printf(TEXT("The match goes where %s's %s says at once, without the asset's Per Bone Overrides. Clear them, and smooth the variable in simulated code with SetFloat's damp time."), *Space->GetName(), *Space->GetBlendParameter(0).DisplayName));
	}
	FPurrAnimGraph::FMotion New;
	New.Kind = bFlat ? EMotion::Blend1D : EMotion::Triangles2D;
	New.X = AsParameter(X);
	New.Y = bFlat ? INDEX_NONE : AsParameter(Y);
	New.bWrapX = Space->GetBlendParameter(0).bWrapInput;
	New.bWrapY = !bFlat && Space->GetBlendParameter(1).bWrapInput;
	New.bPlane = !bFlat || New.bWrapX;
	New.Low = FVector2D(Space->GetBlendParameter(0).Min, Space->GetBlendParameter(1).Min);
	New.High = FVector2D(Space->GetBlendParameter(0).Max, Space->GetBlendParameter(1).Max);
	// An Unreal without the setting blends the lengths, as the setting has it
	const FBoolProperty* Lengths = FindFProperty<FBoolProperty>(UBlendSpace::StaticClass(), TEXT("bUseLegacySamplePointAnimationLengthCalculations"));
	New.bPaces = Lengths && !Lengths->GetPropertyValue_InContainer(Space);
	New.Tells = Space->NotifyTriggerMode == ENotifyTriggerMode::AllAnimations ? FPurrAnimGraph::ETells::All
		: Space->NotifyTriggerMode == ENotifyTriggerMode::None ? FPurrAnimGraph::ETells::None : FPurrAnimGraph::ETells::Most;
	FRound Own;
	const FRound* Round = nullptr;
	const bool bForward = !Samples.ContainsByPredicate([](const FBlendSample& One) { return One.Animation && One.RateScale * One.Animation->RateScale <= 0; });
	if (Node->IsA<UAnimGraphNode_BlendSpacePlayer>() && Space->bAllowMarkerBasedSync && bForward)
	{
		GroupOf(Node, How);
		TArray<const UAnimSequenceBase*> All;
		for (const int32 i : Order) All.Add(Samples[i].Animation);
		Round = RoundFor(Node, How, All[0], bLoop);
		if (!Round)
		{
			Own = RoundOf(All, bLoop, true);
			Round = &Own;
			if (!bLoop && Own.Names.IsEmpty() && RoundOf(All, true, true).Names.Num())
			{
				Warn(Node, FString::Printf(TEXT("%s plays once here, and its animations have different numbers of sync markers, so the match keeps them in step by how far through each is. Give them as many."), *Space->GetName()));
			}
		}
	}
	else if (Node->IsA<UAnimGraphNode_BlendSpacePlayer>())
	{
		GroupOf(Node, How);
	}
	Of.Init(INDEX_NONE, Samples.Num());
	for (const int32 i : Order)
	{
		const FBlendSample& Sample = Samples[i];
#if !UE_VERSION_OLDER_THAN(5, 8, 0)
		if (Sample.bMirror)
		{
			Fail(Node, FString::Printf(TEXT("%s has a mirrored sample, and the match doesn't mirror animations. Give it one that was mirrored in the editor."), *Space->GetName()));
		}
#endif
#if UE_VERSION_OLDER_THAN(5, 7, 0)
		const int32 Frame = INDEX_NONE;
#else
		const int32 Frame = Sample.bUseSingleFrameForBlending ? int32(Sample.FrameIndexToSample) : INDEX_NONE;
#endif
		Of[i] = New.Children.Num();
		FPurrAnimGraph::FChild Its;
		Its.Motion = ClipMotion(Sample.Animation, bLoop, Node, Frame, Round);
		New.bLed |= !Space->bShouldMatchSyncPhases && Into.Motions[Its.Motion].Marks.Num();
		Its.Place = FVector2D(Sample.SampleValue.X, Sample.SampleValue.Y);
		Its.Rate = Sample.RateScale * Sample.Animation->RateScale;
		New.Children.Add(Its);
	}
	if (!bFlat)
	{
		const UBlendSpace* Its = Space;
		if (Space->bInterpolateUsingGrid) // Then it keeps no triangles: a copy makes them
		{
			UBlendSpace* Copy = DuplicateObject<UBlendSpace>(Space, GetTransientPackage());
			Copy->bInterpolateUsingGrid = false;
			Copy->ResampleData();
			Its = Copy;
		}
		const FBlendSpaceData& Data = Its->GetBlendSpaceData();
		for (const FBlendSpaceTriangle& One : Data.Triangles)
		{
			for (const int32 i : One.SampleIndices) New.Triangles.Add(Of.IsValidIndex(i) ? FMath::Max(Of[i], 0) : 0);
		}
		for (const FBlendSpaceSegment& One : Data.Triangles.IsEmpty() ? Data.Segments : TArray<FBlendSpaceSegment>()) // Its samples are on one line
		{
			for (const int32 i : { One.SampleIndices[0], One.SampleIndices[1], One.SampleIndices[1] }) New.Triangles.Add(Of.IsValidIndex(i) ? FMath::Max(Of[i], 0) : 0);
		}
		if (New.Triangles.IsEmpty())
		{
			New.Triangles = { 0, 0, 0 };
		}
	}
	return Into.Motions.Add(New);
}

// What a node plays, inside a state or a blend
int32 FPurrAnimReader::Motion(const UAnimGraphNode_Base* Node, FTiming& How)
{
	const bool bPlays = Node->IsA<UAnimGraphNode_SequencePlayer>();
	if (bPlays || Node->IsA<UAnimGraphNode_SequenceEvaluator>())
	{
		const UAnimSequenceBase* Of = Cast<UAnimSequenceBase>(AssetOf(Node, TEXT("Sequence")));
		if (!Of)
		{
			return INDEX_NONE;
		}
		const double Length = FMath::Max(double(Of->GetPlayLength()), UE_SMALL_NUMBER);
		if (!bPlays)
		{
			const UAnimSequence* Frames = Cast<UAnimSequence>(Of);
			const bool bFrame = HasBool(Node, TEXT("bUseExplicitFrame")) && Frames;
			const FValue At = Value(Node, bFrame ? TEXT("ExplicitFrame") : TEXT("ExplicitTime"));
			if (At.bFailed)
			{
				return INDEX_NONE;
			}
			How.TimeParameter = AsParameter(At);
			const FAnimNode_SequenceEvaluator& Its = CastChecked<UAnimGraphNode_SequenceEvaluator>(Node)->Node;
			const bool bPut = Its.GetTeleportToExplicitTime() && Its.GetGroupName().IsNone() && Its.GetGroupMethod() != EAnimSyncMethod::Graph;
			How.Way = bPut ? EWay::None : HasBool(Node, TEXT("bShouldLoop")) ? EWay::Nearest : EWay::Straight;
			const ESequenceEvalReinit::Type Begins = Its.GetReinitializationBehavior();
			if (!bPut && Begins != ESequenceEvalReinit::ExplicitTime)
			{
				const FValue From = Value(Node, TEXT("StartPosition"));
				How.bWaits = Begins == ESequenceEvalReinit::NoReset;
				if (From.Varies() && !How.bWaits) Fail(Node, TEXT("The match starts an animation at a number. Set Start Position to one."));
				How.StartsFrom = How.bWaits ? 0 : FMath::Clamp(From.Is / Length, 0.0, 1.0);
			}
			How.TimeScale = (bFrame ? Frames->GetSamplingFrameRate().AsInterval() : 1) / Length;
			return ClipMotion(Of, HasBool(Node, TEXT("bShouldLoop")), Node);
		}
		const FValue Rate = Value(Node, TEXT("PlayRate")), Basis = Value(Node, TEXT("PlayRateBasis")), Start = Value(Node, TEXT("StartPosition"));
		if (Rate.bFailed || Basis.bFailed || Start.bFailed)
		{
			return INDEX_NONE;
		}
		const FInputScaleBiasClampConstants* Scale = Setting<FInputScaleBiasClampConstants>(Node, TEXT("PlayRateScaleBiasClampConstants"));
		if (Basis.Varies() || Start.Varies() || HasBool(Node, TEXT("bStartFromMatchingPose")) || (Scale && (Scale->bMapRange || Scale->bClampResult || Scale->bInterpResult || Scale->Bias != 0)))
		{
			Fail(Node, TEXT("The match plays a sequence from a number, at a Play Rate that's a number or a variable. Leave its Start Position, Play Rate Basis, bias, range and Start From Matching Pose without a variable or as they come, and set the rate's variable to what's wanted in simulated code."));
		}
		How.Speed = (Rate.Varies() ? 1 : Rate.Is) * (Scale ? Scale->Scale : 1) / (Basis.Is != 0 ? Basis.Is : 1) * Of->RateScale;
		How.SpeedParameter = Rate.Parameter;
		How.Start = Start.Is / Length;
		const bool bLoop = Value(Node, TEXT("bLoopAnimation")).Is != 0;
		GroupOf(Node, How);
		return ClipMotion(Of, bLoop, Node, INDEX_NONE, How.Speed > 0 ? RoundFor(Node, How, Of, bLoop) : nullptr);
	}
	if (IsPlayer(Node))
	{
		return BlendMotion(Node, How);
	}
	FPurrAnimGraph::FMotion New;
	if (Node->IsA<UAnimGraphNode_TwoWayBlend>())
	{
		const FAlpha Alpha = AlphaOf(Node);
		if (Alpha.Fades)
		{
			Fail(Node, TEXT("Inside a state, a Blend goes by a number. Use Blend Poses by Bool for a bool."));
		}
		if (Alpha.Is.bFailed || Alpha.Fades)
		{
			return INDEX_NONE;
		}
		New.Kind = EMotion::Blend1D;
		New.X = AsParameter(Alpha.Is);
		New.Children.SetNum(2);
		New.Children[1].Place.X = 1;
		Child(Node, InputOf(Node, TEXT("A")), New.Children[0], How);
		Child(Node, InputOf(Node, TEXT("B")), New.Children[1], How);
		New.bLed = LedBy(New.Children);
		return Into.Motions.Add(New);
	}
	if (Node->IsA<UAnimGraphNode_MultiWayBlend>())
	{
		const FInputScaleBias* Scale = Setting<FInputScaleBias>(Node, TEXT("AlphaScaleBias"));
		New.Kind = EMotion::Direct;
		New.bNormalized = HasBool(Node, TEXT("bNormalizeAlpha"));
		for (int32 i = 0; const UEdGraphPin* One = InputOf(Node, *FString::Printf(TEXT("Poses_%d"), i)); i++)
		{
			FValue Weight = Value(Node, FString::Printf(TEXT("DesiredAlphas_%d"), i));
			if (Weight.bFailed)
			{
				return INDEX_NONE;
			}
			if (Scale && (Scale->Scale != 1 || Scale->Bias != 0))
			{
				if (Weight.Varies()) Fail(Node, TEXT("The match takes the variables of a Blend Multi's alphas as they are. Leave its Alpha Scale Bias as it comes, and set the variables to what's wanted in simulated code."));
				Weight.Is = Scale->ApplyTo(float(Weight.Is));
			}
			FPurrAnimGraph::FChild Its;
			Its.Weight = AsParameter(Weight);
			Child(Node, One, Its, How);
			New.Children.Add(Its);
		}
		New.bLed = LedBy(New.Children);
		return Into.Motions.Add(New);
	}
	Fail(Node, TEXT("The match doesn't play this inside a state. Give each of its poses a state, or move it out into the AnimGraph."));
	return INDEX_NONE;
}
