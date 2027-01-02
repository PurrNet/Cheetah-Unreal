#include "PurrAnimator.h"

#include "Animation/AnimBlueprintGeneratedClass.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Misc/Crc.h"
#include "PurrAnimInstance.h"
#include "PurrAnimatorsShown.h"
#include "PurrMatch.h"
#include "PurrModule.h"
#include "PurrNames.h"

int32 Purr::NameHash(const FString& Name)
{
	FString Small = Name;
	for (TCHAR& Letter : Small)
	{
		Letter = Letter >= 'A' && Letter <= 'Z' ? TCHAR(Letter + 32) : Letter;
	}
	const FTCHARToUTF8 Bytes(*Small);
	return int32(FCrc::MemCrc32(Bytes.Get(), Bytes.Length()));
}

int32 Purr::NameHash(FName Name)
{
	static TMap<FName, int32> Known;
	const int32* Is = Known.Find(Name);
	return Is ? *Is : Known.Add(Name, NameHash(Name.ToString()));
}

namespace
{
	template<typename T> const T* At(const TArray<T>& List, int32 Index)
	{
		return List.IsValidIndex(Index) ? &List[Index] : nullptr;
	}
}

bool FAnimatorStateInfo::IsName(FName State) const
{
	const int32 Hash = Purr::NameHash(State);
	return Path != 0 && (Hash == Name || Hash == Path);
}

USkeletalMeshComponent* UPurrAnimatorComponent::FindMesh(FString* Why) const
{
	if (USkeletalMeshComponent* Known = Playing.Get())
	{
		return Known;
	}
	const AActor* Actor = GetOwner();
	const auto Plays = [](const USkeletalMeshComponent* One) { return One->GetAnimationMode() == EAnimationMode::AnimationBlueprint && Cast<UAnimBlueprintGeneratedClass>(One->AnimClass); };
	const auto Say = [Why](const FString& What) { if (Why) { *Why = What; } };
	const auto Keep = [this](USkeletalMeshComponent* One) // While it plays: in the editor another may be picked
	{
		Playing = GetWorld() && GetWorld()->IsGameWorld() ? One : nullptr;
		return One;
	};
	if (!Actor)
	{
		return nullptr;
	}
	if (Mesh.ComponentProperty != NAME_None || !Mesh.PathToComponent.IsEmpty())
	{
		USkeletalMeshComponent* Is = Cast<USkeletalMeshComponent>(Mesh.GetComponent(const_cast<AActor*>(Actor)));
		if (!Is || !Plays(Is))
		{
			Say(FString::Printf(TEXT("%s's Purr Animator plays %s, which %s. Pick a Skeletal Mesh Component with one in the Purr Animator's Details, under Mesh."), *Actor->GetActorNameOrLabel(),
				Is ? *Is->GetName() : *Mesh.ComponentProperty.ToString(), Is ? TEXT("doesn't use an Animation Blueprint") : TEXT("isn't a Skeletal Mesh Component of the Actor's")));
			return nullptr;
		}
		return Keep(Is);
	}
	TInlineComponentArray<USkeletalMeshComponent*> All(Actor);
	TArray<USkeletalMeshComponent*> Of = TArray<USkeletalMeshComponent*>(All).FilterByPredicate(Plays);
	if (Of.Num() == 1)
	{
		return Keep(Of[0]);
	}
	Say(Of.IsEmpty()
		? FString::Printf(TEXT("%s has a Purr Animator, and none of its Skeletal Mesh Components has an Animation Blueprint to play. Set one's Animation Mode to Use Animation Blueprint, and its Anim Class."), *Actor->GetActorNameOrLabel())
		: FString::Printf(TEXT("%s has a Purr Animator and %d Skeletal Mesh Components with an Animation Blueprint, %s and %s among them. Pick the one it plays in the Purr Animator's Details, under Mesh."), *Actor->GetActorNameOrLabel(), Of.Num(), *Of[0]->GetName(), *Of[1]->GetName()));
	return nullptr;
}

void UPurrAnimatorComponent::BeginPlay()
{
	Super::BeginPlay();
	if (!Cast<ASimulatedActor>(GetOwner()))
	{
		UE_LOG(LogPurr, Error, TEXT("%s is on %s, which isn't a simulated Actor, so the match doesn't have it. Make the Actor's class derive from ASimulatedActor, in a Blueprint by Reparent Blueprint."),
			*GetName(), *GetNameSafe(GetOwner()));
	}
}

// By what USkeletalMeshComponent::ShouldUpdateTransform asks once the mesh ticks, as that isn't known yet
bool UPurrAnimatorComponent::IsDrawn() const
{
	const USkeletalMeshComponent* Its = Playing.Get();
	if (!Its || Its->bRecentlyRendered || Its->GetLastRenderTime() > Its->GetWorld()->TimeSeconds - 1.0f)
	{
		return true;
	}
	const EVisibilityBasedAnimTickOption When = Its->VisibilityBasedAnimTickOption;
	return When == EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones
		|| (When == EVisibilityBasedAnimTickOption::OnlyTickMontagesAndRefreshBonesWhenPlayingMontages && Its->GetAnimInstance() && Its->GetAnimInstance()->IsAnyMontagePlaying());
}

void UPurrAnimatorComponent::Show(TSharedPtr<Purr::FAnimatorShown> Is)
{
	Shown = Is;
	FString Why;
	USkeletalMeshComponent* Plays = FindMesh(&Why);
	if (!Plays)
	{
		if (!bSaid && !Why.IsEmpty())
		{
			UE_LOG(LogPurr, Error, TEXT("%s"), *Why);
		}
		bSaid = true;
		return;
	}
	if (!Cast<UPurrAnimInstance>(Plays->GetAnimInstance()))
	{
		const TSubclassOf<UAnimInstance> Its = Plays->AnimClass;
		Blueprint = GetPathNameSafe(Its);
		Plays->SetAnimInstanceClass(UPurrAnimInstance::StaticClass()); // (none is made with no Skeletal Mesh yet)
		Plays->AnimClass = Its; // Still what it plays, to a build and to its Actor made again as its Blueprint is compiled
	}
	if (UPurrAnimInstance* Runs = Cast<UPurrAnimInstance>(Plays->GetAnimInstance()))
	{
		Runs->Animator = this; // (also where the mesh is another Actor's)
	}
}

// ...each once, also where the match took some ticks back and made them again: then what plays is a little before where
// it was, and nothing is heard until it's past that
void UPurrAnimatorComponent::Hear(FAnimNotifyQueue& Queue)
{
	constexpr float Again = 0.15f;
	if (!Shown)
	{
		return;
	}
	TArray<FHeard> Now;
	for (const Purr::FAnimatorShown::FClip& Clip : Shown->Clips)
	{
		const TObjectPtr<UAnimSequenceBase>* Its = Sequences.Find(Clip.Hash);
		const Purr::FAnimatorNames::FClip* Named = Shown->Names ? Shown->Names->Clips.Find(Clip.Hash) : nullptr;
		const bool bLoop = Named && Named->bLoop;
		const float Length = Its && *Its ? (*Its)->GetPlayLength() : 0;
		FHeard* Was = nullptr;
		for (FHeard& One : Heard)
		{
			if (!One.bTaken && One.Clip == Clip.Hash && One.Layer == Clip.Layer && Clip.Time > One.Time - FMath::Min(Again, Length / 2) && (!Was || One.Time > Was->Time))
			{
				Was = &One;
			}
		}
		float From = Was ? Was->Time : Clip.Time < Again ? -1.0f : Clip.Time; // From its very start, where it starts
		if (Was)
		{
			Was->bTaken = true;
		}
		Now.Add({ Clip.Hash, Clip.Layer, FMath::Max(From, Clip.Time), false });
		if (Length <= 0 || (*Its)->Notifies.IsEmpty())
		{
			continue;
		}
		FAnimNotifyContext Passed;
		const float To = FMath::Max(From, Clip.Time);
		From = FMath::Max(From, To - Length - 1); // A round at most
		float Start = From;
		do
		{
			const float Round = bLoop ? FMath::Max(FMath::FloorToFloat(Start / Length), 0.0f) * Length : 0;
			const float End = bLoop ? FMath::Min(To, Round + Length) : To;
			(*Its)->GetAnimNotifiesFromDeltaPositions(FMath::Min(Start - Round, Length), FMath::Min(End - Round, Length), Passed);
			if (End >= To)
			{
				break;
			}
			Start = End;
		}
		while (true);
		Queue.AddAnimNotifies(true, Passed.ActiveNotifies, Clip.Weight);
	}
	Heard = MoveTemp(Now);
}

float UPurrAnimatorComponent::GetFloat(FName Parameter) const
{
	const int32 Index = Shown ? Shown->Parameters.IndexOfByKey(Purr::NameHash(Parameter)) : INDEX_NONE;
	const float* Is = Index == INDEX_NONE ? nullptr : At(Shown->Values, Index);
	return Is ? *Is : 0;
}

FString UPurrAnimatorComponent::GetCurrentStateName(int32 Layer) const
{
	const Purr::FAnimatorShown::FState* Is = Shown && Layer >= 0 && Layer < Shown->Layers.Num() ? At(Shown->States, Layer) : nullptr;
	const FString* Name = Is && Shown->Names ? Shown->Names->States.Find(Is->Name) : nullptr;
	return Name ? *Name : FString();
}

FAnimatorStateInfo UPurrAnimatorComponent::GetCurrentAnimatorStateInfo(int32 Layer) const
{
	FAnimatorStateInfo Info;
	if (const Purr::FAnimatorShown::FState* Is = Shown && Layer >= 0 ? At(Shown->States, Layer) : nullptr; Is && Is->State >= 0)
	{
		Info.NormalizedTime = Is->NormalizedTime;
		Info.Length = Is->Length;
		Info.Speed = Is->Speed;
		Info.SpeedMultiplier = Is->SpeedMultiplier;
		Info.bLoop = Is->bLoop;
		Info.Name = Is->Name;
		Info.Path = Is->Path;
	}
	return Info;
}

FAnimatorStateInfo UPurrAnimatorComponent::GetNextAnimatorStateInfo(int32 Layer) const
{
	return Shown && Layer >= 0 && Layer < Shown->Layers.Num() ? GetCurrentAnimatorStateInfo(Shown->Layers.Num() + Layer) : FAnimatorStateInfo();
}

bool UPurrAnimatorComponent::IsInTransition(int32 Layer) const
{
	const Purr::FAnimatorShown::FState* To = Shown && Layer >= 0 && Layer < Shown->Layers.Num() ? At(Shown->States, Shown->Layers.Num() + Layer) : nullptr;
	return To && To->State >= 0;
}

FAnimatorTransitionInfo UPurrAnimatorComponent::GetAnimatorTransitionInfo(int32 Layer) const
{
	FAnimatorTransitionInfo Info;
	if (const Purr::FAnimatorShown::FTransition* Is = Shown ? At(Shown->Transitions, Layer) : nullptr)
	{
		Info.NormalizedTime = Is->NormalizedTime;
		Info.Duration = Is->Duration;
	}
	return Info;
}

bool UPurrAnimatorComponent::HasState(int32 Layer, FName State) const
{
	const int32 Hash = Purr::NameHash(State);
	return Shown && Shown->Keys.ContainsByPredicate([Layer, Hash](const Purr::FAnimatorShown::FKey& One) { return (Layer < 0 || One.Layer == Layer) && (One.Hash == Hash || One.Path == Hash); });
}

int32 UPurrAnimatorComponent::GetLayerIndex(FName Layer) const
{
	return Shown ? Shown->Layers.IndexOfByKey(Layer) : INDEX_NONE;
}

float UPurrAnimatorComponent::GetLayerWeight(int32 Layer) const
{
	const float* Is = Shown ? At(Shown->Weights, Layer) : nullptr;
	return Is ? *Is : 0;
}

float UPurrAnimatorComponent::GetPlayRate() const
{
	return Shown ? Shown->Speed : 1;
}

bool UPurrAnimatorComponent::GetApplyRootMotion() const
{
	return Shown && Shown->bRootMotion;
}

FVector UPurrAnimatorComponent::GetDeltaPosition() const
{
	const AActor* Actor = GetOwner();
	return Shown && Actor ? Actor->GetActorTransform().TransformVector(FVector(Shown->Moved)) : FVector::ZeroVector;
}

FQuat UPurrAnimatorComponent::GetDeltaQuat() const
{
	const AActor* Actor = GetOwner();
	const FQuat Faces = Actor ? Actor->GetActorQuat() : FQuat::Identity;
	return Shown ? Faces * FQuat(Shown->Turned) * Faces.Inverse() : FQuat::Identity;
}

FTransform UPurrAnimatorComponent::GetSocketTransform(FName Socket) const
{
	const USkeletalMeshComponent* Plays = FindMesh();
	return Plays ? Plays->GetSocketTransform(Socket) : GetOwner() ? GetOwner()->GetActorTransform() : FTransform::Identity;
}

bool UPurrAnimatorComponent::DoesSocketExist(FName Socket) const
{
	const USkeletalMeshComponent* Plays = FindMesh();
	return Plays && Plays->DoesSocketExist(Socket);
}
