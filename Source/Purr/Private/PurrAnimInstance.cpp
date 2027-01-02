#include "PurrAnimInstance.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "PurrAnimator.h"

// Known before the mesh is posed for the first time, which Unreal does as it makes this
void UPurrAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	Animator = GetOwningActor() ? GetOwningActor()->FindComponentByClass<UPurrAnimatorComponent>() : nullptr;
}

void UPurrAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	if (Animator)
	{
		Animator->Hear(NotifyQueue);
	}
}

void FPurrAnimInstanceProxy::Initialize(UAnimInstance* Instance)
{
	FAnimInstanceProxy::Initialize(Instance);
	bLearnt = false;
}

// Which bone of the match's each of the mesh's is, and what of the mesh each montage slot is over
void FPurrAnimInstanceProxy::Learn(const UAnimInstance* Instance, const Purr::FAnimatorShown& Is)
{
	const USkeletalMeshComponent* Component = GetSkelMeshComponent();
	const USkeletalMesh* Asset = Component ? Component->GetSkeletalMeshAsset() : nullptr;
	if (bLearnt && Mesh.Get() == Asset && Controller == Is.Controller)
	{
		return;
	}
	bLearnt = true;
	Mesh = Asset;
	Controller = Is.Controller;
	BoneOf.Reset();
	Slots.Reset();
	if (!Asset)
	{
		return;
	}
	const FReferenceSkeleton& Bones = Asset->GetRefSkeleton();
	for (int32 i = 0; i < Bones.GetNum(); i++)
	{
		BoneOf.Add(Is.Bones.IndexOfByKey(Bones.GetBoneName(i)));
	}
	const TArray<Purr::FAnimatorNames::FSlot>* Its = Is.Names ? Is.Names->Slots.Find(CastChecked<UPurrAnimInstance>(Instance)->Animator->Blueprint) : nullptr;
	for (const Purr::FAnimatorNames::FSlot& One : Its ? *Its : TArray<Purr::FAnimatorNames::FSlot>())
	{
		FSlot& Slot = Slots.AddDefaulted_GetRef();
		Slot.Name = One.Name;
		for (int32 i = 0; One.Bones.Num() && i < Bones.GetNum(); i++)
		{
			Slot.Bones.Add(One.Bones.FindRef(Bones.GetBoneName(i)));
		}
		RegisterSlotNodeWithAnimInstance(Slot.Name);
	}
}

void FPurrAnimInstanceProxy::PreUpdate(UAnimInstance* Instance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
	UPurrAnimatorComponent* Animator = CastChecked<UPurrAnimInstance>(Instance)->Animator;
	const TSharedPtr<Purr::FAnimatorShown> Is = Animator ? Animator->Shown : nullptr;
	if (!Is)
	{
		return;
	}
	Learn(Instance, *Is);
	if (Is->bDrawn)
	{
		Pose = Is->Pose;
	}
	Curves.Reset();
	for (const Purr::FAnimatorShown::FClip& Clip : Is->Clips)
	{
		const Purr::FAnimatorNames::FClip* Named = Is->Names ? Is->Names->Clips.Find(Clip.Hash) : nullptr;
		TObjectPtr<UAnimSequenceBase>* Known = Animator->Sequences.Find(Clip.Hash);
		if (!Known)
		{
			Known = &Animator->Sequences.Add(Clip.Hash, Named ? LoadObject<UAnimSequenceBase>(nullptr, *Named->Path) : nullptr);
		}
		if (const UAnimSequenceBase* Of = *Known)
		{
			const float Length = Of->GetPlayLength();
			Curves.Add({ Of, Clip.Weight, Named && Named->bLoop && Length > 0 ? FMath::Fmod(Clip.Time, Length) : FMath::Min(Clip.Time, Length) });
		}
	}
}

void FPurrAnimInstanceProxy::Update(float DeltaSeconds)
{
	FAnimInstanceProxy::Update(DeltaSeconds);
	for (FSlot& Slot : Slots) // As a Slot node in the Animation Blueprint does
	{
		GetSlotWeight(Slot.Name, Slot.Weight, Slot.SourceWeight, Slot.TotalWeight);
		UpdateSlotNodeWeight(Slot.Name, Slot.Weight, 1.0f);
	}
}

bool FPurrAnimInstanceProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();
	const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
	for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
	{
		const int32 OfMesh = Bones.MakeMeshPoseIndex(Bone).GetInt();
		const int32 Of = BoneOf.IsValidIndex(OfMesh) ? BoneOf[OfMesh] : INDEX_NONE;
		if (Pose.IsValidIndex(Of))
		{
			Output.Pose[Bone] = Pose[Of];
		}
	}
	for (const FCurves& One : Curves)
	{
		FBlendedCurve Its;
		Its.InitFrom(Output.Curve);
		One.Of->EvaluateCurveData(Its, FAnimExtractContext(double(One.Time)));
		Output.Curve.Accumulate(Its, One.Weight);
	}
	for (const FSlot& Slot : Slots)
	{
		if (Slot.Weight <= ZERO_ANIMWEIGHT_THRESH)
		{
			continue;
		}
		FPoseContext Under(Output);
		Under = Output;
		FAnimationPoseData From(Under), To(Output);
		SlotEvaluatePose(Slot.Name, From, Slot.SourceWeight, To, Slot.Weight, Slot.TotalWeight);
		if (Slot.Bones.Num())
		{
			for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				const int32 OfMesh = Bones.MakeMeshPoseIndex(Bone).GetInt();
				const float Part = Slot.Bones.IsValidIndex(OfMesh) ? Slot.Bones[OfMesh] : 0;
				FTransform Is = Under.Pose[Bone];
				Is.BlendWith(Output.Pose[Bone], Part);
				Output.Pose[Bone] = Is;
			}
		}
	}
	return true;
}
