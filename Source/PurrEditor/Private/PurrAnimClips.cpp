#include "PurrAnimClips.h"

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "Animation/AttributesRuntime.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/MemStack.h"

namespace
{
	template <typename T>
	void Put(TArray<uint8>& Out, const T& Is)
	{
		Out.Append(reinterpret_cast<const uint8*>(&Is), sizeof Is);
	}

	void Put(TArray<uint8>& Out, const FVector& V)
	{
		for (const double Is : { V.X, V.Y, V.Z })
		{
			Put(Out, float(Is) + 0.f); // With no -0, so the same pose is the same bytes
		}
	}

	void Put(TArray<uint8>& Out, const FQuat& Q)
	{
		const FQuat Its = Q.GetNormalized();
		for (const double Is : { Its.X, Its.Y, Its.Z, Its.W })
		{
			Put(Out, float(Is) + 0.f);
		}
	}
}

FPurrAnimClip::FPurrAnimClip(const FPurrAnimGraph& Graph, const FPurrAnimGraph::FClip& Clip, const USkeletalMesh* Mesh)
{
	const UAnimSequenceBase* Of = Clip.Of;
	const UAnimSequence* Sequence = Cast<UAnimSequence>(Of);
	const int32 Bones = Mesh->GetRefSkeleton().GetNum();
	const double Whole = Of ? Of->GetPlayLength() : 0;
	Length = Whole > 0 ? Whole : 1;
	Frames = Whole > 0 && Clip.Frame == INDEX_NONE ? FMath::Max(Of->GetNumberOfSampledKeys(), 2) : 1;
	Rate = Frames > 1 ? (Frames - 1) / Length : 1;
	bRooted = Graph.bExtractsRoot && Frames > 1 && !Clip.bAdds && Of->HasRootMotion();
	TrackOf.Init(INDEX_NONE, Graph.Bones.Num());
	const double Holds = Clip.Frame == INDEX_NONE || !Of ? 0 : FMath::Clamp(Of->GetSamplingFrameRate().AsSeconds(Clip.Frame), 0.0, Whole);
	const auto At = [&](int32 Frame) { return Frame == 0 ? Holds : Frame == Frames - 1 ? Whole : Frame / Rate; };

	TArray<FTransform> Poses; // Each frame's, a bone after the other
	Poses.Reserve(Frames * Bones);
	if (Of)
	{
		const FMemMark Mark(FMemStack::Get());
		TArray<FBoneIndexType> All;
		for (int32 b = 0; b < Bones; b++)
		{
			All.Add(FBoneIndexType(b));
		}
		FBoneContainer Container(All, UE::Anim::FCurveFilterSettings(), *const_cast<USkeletalMesh*>(Mesh));
		Container.SetUseRAWData(true); // As it was imported: its compressed data may not be there yet
		// A mesh space turn is on the mesh, and the match has them on the Actor, which the mesh is turned on
		const FQuat Turned = Sequence && Clip.bAdds && Sequence->AdditiveAnimType == AAT_RotationOffsetMeshSpace ? Graph.Bones[0].Rest.GetRotation() : FQuat::Identity;
		for (int32 Frame = 0; Frame < Frames; Frame++)
		{
			const FMemMark Its(FMemStack::Get());
			FCompactPose Pose;
			Pose.SetBoneContainer(&Container);
			FBlendedCurve Curve;
			Curve.InitFrom(Container);
			UE::Anim::FStackAttributeContainer Attributes;
			if (Clip.bAdds)
			{
				Pose.ResetToAdditiveIdentity();
			}
			else
			{
				Pose.ResetToRefPose();
			}
			FAnimationPoseData Into(Pose, Curve, Attributes);
			FAnimExtractContext When(At(Frame), bRooted);
			When.bExtractWithRootMotionProvider = false;
			Of->GetAnimationPose(Into, When);
			for (int32 b = 0; b < Bones; b++)
			{
				const FCompactPoseBoneIndex Index = Container.MakeCompactPoseIndex(FMeshPoseBoneIndex(b));
				FTransform& Is = Poses.Add_GetRef(Index.IsValid() ? Pose[Index] : Clip.bAdds ? FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector) : Mesh->GetRefSkeleton().GetRefBonePose()[b]);
				Is.SetRotation(Turned * Is.GetRotation() * Turned.Inverse());
			}
		}
	}
	TArray<int32> Moved; // Each track's bone
	for (int32 b = 0; b < Bones && Of; b++)
	{
		const FTransform Rests = Clip.bAdds ? FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector) : Graph.Bones[b + 1].Rest;
		for (int32 Frame = 0; Frame < Frames; Frame++)
		{
			if (!Poses[Frame * Bones + b].Equals(Rests, 1e-5))
			{
				TrackOf[b + 1] = Moved.Add(b);
				break;
			}
		}
	}
	Tracks = Moved.Num();

	Samples.Append(reinterpret_cast<const uint8*>("PURRCLIP"), 8);
	Put(Samples, uint32(1));
	Put(Samples, uint32(Tracks));
	Put(Samples, uint32(Frames));
	Put(Samples, uint32(bRooted ? 1 : 0));
	for (int32 Frame = 0; Frame < Frames; Frame++)
	{
		for (const int32 b : Moved)
		{
			const FTransform& Is = Poses[Frame * Bones + b];
			Put(Samples, Is.GetLocation());
			Put(Samples, Is.GetRotation());
			Put(Samples, Is.GetScale3D());
		}
	}
	for (int32 Frame = 0; bRooted && Frame < Frames; Frame++) // How far the Actor went since it started
	{
		FAnimExtractContext When(0.0, true);
		When.bExtractWithRootMotionProvider = false;
		const FTransform& On = Graph.Bones[0].Rest;
		const FTransform Went = On.Inverse() * (Frame ? Of->ExtractRootMotionFromRange(0, At(Frame), When) : FTransform::Identity) * On;
		Put(Samples, Went.GetLocation());
		Put(Samples, Went.GetRotation());
	}
}
