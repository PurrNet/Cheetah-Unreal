#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "Simulated.h"
#include "PurrAnimator.generated.h"

class UAnimSequenceBase;
class USkeletalMeshComponent;
struct FAnimNotifyQueue;
namespace Purr { struct FAnimatorShown; }

/** What a layer of an animator plays, or goes on to. */
USTRUCT(BlueprintType)
struct PURR_API FAnimatorStateInfo
{
	GENERATED_BODY()

	/** How many times it has played through, with how far it is through this one: 2.5 is half way through its third. */
	UPROPERTY(BlueprintReadOnly, Category = "Animator")
	float NormalizedTime = 0;
	/** In seconds, at the speed it plays at. */
	UPROPERTY(BlueprintReadOnly, Category = "Animator")
	float Length = 0;
	/** How fast its state plays: 1 is as the animation was made. */
	UPROPERTY(BlueprintReadOnly, Category = "Animator")
	float Speed = 0;
	/** What a variable of the Animation Blueprint makes that times, or 1. */
	UPROPERTY(BlueprintReadOnly, Category = "Animator")
	float SpeedMultiplier = 1;
	/** Whether it starts over when it ends. */
	UPROPERTY(BlueprintReadOnly, Category = "Animator")
	bool bLoop = false;

	/** By its name in the Animation Blueprint, or with its layer's: Swing, or Upper Body.Swing. */
	bool IsName(FName State) const;

private:
	friend class UPurrAnimatorComponent;
	int32 Name = 0, Path = 0; // Hashes of both
};

/** Where a layer of an animator is between two states. */
USTRUCT(BlueprintType)
struct PURR_API FAnimatorTransitionInfo
{
	GENERATED_BODY()

	/** From 0 to 1. */
	UPROPERTY(BlueprintReadOnly, Category = "Animator")
	float NormalizedTime = 0;
	/** In seconds. */
	UPROPERTY(BlueprintReadOnly, Category = "Animator")
	float Duration = 0;
};

/**
 * Plays an Animation Blueprint in the match: its state machines run in simulated code's ticks, the same on every machine,
 * so a hit is held against the pose everyone sees. It plays the Skeletal Mesh Component of its Actor whose Anim Class is an
 * Animation Blueprint, and simulated code sets that Blueprint's variables, which its transitions compare.
 *
 * Animator->SetFloat(TEXT("Speed"), 300); Animator->SetTrigger(TEXT("Swing")); Every Get... reads in Tick and an Event Graph
 * too, as the last frame showed the animator.
 */
UCLASS(ClassGroup = (Purr), meta = (BlueprintSpawnableComponent), HideCategories = (Activation, AssetUserData, Collision, Cooking, Tags, Sockets, ComponentTick, Variable, Navigation, Replication, ComponentReplication))
class PURR_API UPurrAnimatorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** What it plays, where its Actor has more than one Skeletal Mesh Component with an Animation Blueprint. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Animator", meta = (UseComponentPicker, AllowedClasses = "/Script/Engine.SkeletalMeshComponent"))
	FComponentReference Mesh;

	// The Animation Blueprint's variables

	/** The value of one of the Animation Blueprint's variables. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	float GetFloat(FName Parameter) const;
	/** A whole number, or an enum as the number it is. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	int32 GetInteger(FName Parameter) const { return int32(GetFloat(Parameter)); }
	/** Whether a bool, or a trigger, is on. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	bool GetBool(FName Parameter) const { return GetFloat(Parameter) != 0; }

	/** With a Damp Time it goes there over about so many seconds, a step each call: Delta Time is what a step takes, Match Delta Time. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void SetFloat(FName Parameter, float Value, float DampTime = 0, float DeltaTime = 0) { Purr::OnlySimulated(TEXT("SetFloat")); }
	/** A whole number, or an enum by the number it is. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void SetInteger(FName Parameter, int32 Value) { Purr::OnlySimulated(TEXT("SetInteger")); }
	/** Turns a bool on or off. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void SetBool(FName Parameter, bool bValue) { Purr::OnlySimulated(TEXT("SetBool")); }
	/** Sets a bool that the first transition it lets through turns off again. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void SetTrigger(FName Parameter) { Purr::OnlySimulated(TEXT("SetTrigger")); }
	/** Turns off what SetTrigger turned on, where no transition took it yet. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void ResetTrigger(FName Parameter) { Purr::OnlySimulated(TEXT("ResetTrigger")); }

	// Its states

	/** Goes to a state at once, with no blend. A Layer of -1 is the first that has it, and a Normalized Time of -1 its start, or where it is if it plays already. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void Play(FName State, int32 Layer = -1, float NormalizedTime = -1) { Purr::OnlySimulated(TEXT("Play")); }
	/** Goes to a state right away, with no blend, from Fixed Time seconds into it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void PlayInFixedTime(FName State, int32 Layer = -1, float FixedTime = -1) { Purr::OnlySimulated(TEXT("PlayInFixedTime")); }
	/** Blends to a state over a part of what plays now: 0.25 is a quarter of its length. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void CrossFade(FName State, float NormalizedTransitionDuration, int32 Layer = -1, float NormalizedTimeOffset = 0) { Purr::OnlySimulated(TEXT("CrossFade")); }
	/** Blends to a state over Fixed Transition Duration seconds. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void CrossFadeInFixedTime(FName State, float FixedTransitionDuration, int32 Layer = -1, float FixedTimeOffset = 0) { Purr::OnlySimulated(TEXT("CrossFadeInFixedTime")); }
	/** Starts it over, its variables as the Animation Blueprint has them. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void Rebind() { Purr::OnlySimulated(TEXT("Rebind")); }

	/** As the Animation Blueprint names it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FString GetCurrentStateName(int32 Layer = 0) const;
	/** What a layer plays now. While it blends, that's the state it comes from. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FAnimatorStateInfo GetCurrentAnimatorStateInfo(int32 Layer = 0) const;
	/** What it blends to: all zeros while it doesn't. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FAnimatorStateInfo GetNextAnimatorStateInfo(int32 Layer = 0) const;
	/** Whether a layer is blending from one state to another. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	bool IsInTransition(int32 Layer = 0) const;
	/** How far a layer's blend is. All zeros while it doesn't blend. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FAnimatorTransitionInfo GetAnimatorTransitionInfo(int32 Layer = 0) const;
	/** With a Layer of -1, whether any layer has it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	bool HasState(int32 Layer, FName State) const;
	/** Whether what a state info tells is a state of a name: Swing, or with its layer's, Upper Body.Swing. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator", meta = (DisplayName = "Is Name (Animator State Info)"))
	static bool IsStateName(const FAnimatorStateInfo& Info, FName State) { return Info.IsName(State); }

	// Its layers

	/** -1 for one it hasn't. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	int32 GetLayerIndex(FName Layer) const;
	/** How much of a layer shows over those below it, from 0 to 1. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	float GetLayerWeight(int32 Layer) const;
	/** From 0 to 1. One whose weight the Animation Blueprint reads from a variable is that variable's again each tick. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void SetLayerWeight(int32 Layer, float Weight) { Purr::OnlySimulated(TEXT("SetLayerWeight")); }

	/** 1 is as the animations were made. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	float GetPlayRate() const;
	/** Plays everything faster or slower: 1 is as the animations were made, 2 twice as fast. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void SetPlayRate(float Rate) { Purr::OnlySimulated(TEXT("SetPlayRate")); }

	// Where its animations move the Actor

	/** Whether they do: at first, where the Animation Blueprint's Root Motion Mode is Root Motion from Everything. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	bool GetApplyRootMotion() const;
	/** Whether its animations move the Actor from now on. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator")
	void SetApplyRootMotion(bool bApply) { Purr::OnlySimulated(TEXT("SetApplyRootMotion")); }
	/** How far its animations' root went in the last tick, in the world. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FVector GetDeltaPosition() const;
	/** How far its animations' root turned in the last tick. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FRotator GetDeltaRotation() const { return GetDeltaQuat().Rotator(); }
	/** How far its animations' root turned in the last tick, as a quaternion. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FQuat GetDeltaQuat() const;

	// Its bones and sockets, in the world

	/** Where a socket or a bone is in the world, in this tick's pose. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FVector GetSocketLocation(FName Socket) const { return GetSocketTransform(Socket).GetLocation(); }
	/** How a socket or a bone is turned in the world, in this tick's pose. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FRotator GetSocketRotation(FName Socket) const { return GetSocketTransform(Socket).Rotator(); }
	/** How a socket or a bone is turned in the world, as a quaternion. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FQuat GetSocketQuaternion(FName Socket) const { return GetSocketTransform(Socket).GetRotation(); }
	/** Where a socket or a bone is in the world and how it's turned, in this tick's pose. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FTransform GetSocketTransform(FName Socket) const;
	/** Where a bone is in the world, in this tick's pose. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	FVector GetBoneLocation(FName Bone) const { return GetSocketLocation(Bone); }
	/** Whether its mesh has a socket or a bone of that name. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Animator")
	bool DoesSocketExist(FName Socket) const;

	// A limb that reaches, and a head that looks: for the tick they're set in, so set them each tick

	/** Where a hand or a foot reaches, by its bone. Its elbow or knee bends as it has to. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetIKPosition(FName Bone, FVector Location) { Purr::OnlySimulated(TEXT("SetIKPosition")); }
	/** From 0, as it's animated, to 1. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetIKPositionWeight(FName Bone, float Weight) { Purr::OnlySimulated(TEXT("SetIKPositionWeight")); }
	/** How that hand or foot is turned in the world. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetIKRotation(FName Bone, FRotator Rotation) { Purr::OnlySimulated(TEXT("SetIKRotation")); }
	/** How that hand or foot is turned in the world, as a quaternion. */
	void SetIKRotation(FName Bone, const FQuat& Rotation) { Purr::OnlySimulated(TEXT("SetIKRotation")); }
	/** How much of that turn it takes: from 0, as it's animated, to 1. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetIKRotationWeight(FName Bone, float Weight) { Purr::OnlySimulated(TEXT("SetIKRotationWeight")); }
	/** Where the elbow or knee above the bone points. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetIKHintPosition(FName Bone, FVector Location) { Purr::OnlySimulated(TEXT("SetIKHintPosition")); }
	/** How much the elbow or knee follows its hint: from 0, not at all, to 1. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetIKHintPositionWeight(FName Bone, float Weight) { Purr::OnlySimulated(TEXT("SetIKHintPositionWeight")); }
	/** The place in the world it looks at. SetLookAtWeight says how much it does. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetLookAtPosition(FVector Location) { Purr::OnlySimulated(TEXT("SetLookAtPosition")); }
	/** How much of the look the whole, the body, the head and the eyes take, and how far the head may turn: a Clamp Weight of 0 lets it turn all the way, 1 not at all. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetLookAtWeight(float Weight, float BodyWeight = 0, float HeadWeight = 1, float EyesWeight = 0, float ClampWeight = 0.5f) { Purr::OnlySimulated(TEXT("SetLookAtWeight")); }
	/** What it looks with, where the skeleton has no bone named head. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Animator|IK")
	void SetLookAtBone(FName Bone) { Purr::OnlySimulated(TEXT("SetLookAtBone")); }

	/** What it plays: Mesh, or the one Skeletal Mesh Component of its Actor with an Animation Blueprint. Null, and Why what to do. */
	USkeletalMeshComponent* FindMesh(FString* Why = nullptr) const;

protected:
	virtual void BeginPlay() override;

private:
	friend class FPurrAnimators;
	friend class UPurrAnimInstance;
	friend struct FPurrAnimInstanceProxy;
	bool IsDrawn() const;                           // Else its mesh leaves its bones as they are, and no pose is made for them
	void Show(TSharedPtr<Purr::FAnimatorShown> Is); // The match's, this frame
	void Hear(FAnimNotifyQueue& Queue);             // The notifies its animations went past since the last frame

	TSharedPtr<Purr::FAnimatorShown> Shown; // Null until the match shows it
	FString Blueprint;                      // The Animation Blueprint in whose place the match's pose is
	mutable TWeakObjectPtr<USkeletalMeshComponent> Playing;
	UPROPERTY(Transient)
	TMap<int32, TObjectPtr<UAnimSequenceBase>> Sequences; // Those shown so far, by their hash
	struct FHeard
	{
		int32 Clip, Layer;
		float Time;
		bool bTaken;
	};
	TArray<FHeard> Heard;
	bool bSaid = false; // That it has nothing to play
};
