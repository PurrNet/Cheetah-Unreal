#pragma once

#include "CoreMinimal.h"
#include "purr_unreal.h"

class ASimulatedActor;
class UPurrAnimatorComponent;

namespace Purr
{
	/** What the editor said of the Animation Blueprints (PurrAnimators.cpp), once a build. */
	struct FAnimatorNames
	{
		struct FSlot // A montage slot, and the parts of its bones that it's over: all of all of them where it has none
		{
			FName Name;
			TMap<FName, float> Bones;
		};
		struct FClip
		{
			FString Path;
			bool bLoop = false;
		};
		TMap<int32, FClip> Clips;              // Each sequence, once as it loops and once as it doesn't
		TMap<int32, FString> States;           // ...and each state's name
		TMap<FString, TArray<FSlot>> Slots;    // An Animation Blueprint's
	};

	/** What an animator plays, as the match's view Animator.Shown left it for this machine (packages/animator/animator.purr). */
	struct FAnimatorShown
	{
		struct FState
		{
			int32 State = -1, Path = 0, Name = 0;
			float NormalizedTime = 0, Length = 0, Speed = 0, SpeedMultiplier = 1;
			bool bLoop = false;
		};
		struct FTransition
		{
			int32 Transition = -1;
			float NormalizedTime = 0, Duration = 0;
		};
		struct FKey
		{
			int32 Hash = 0, Path = 0, Layer = 0;
		};
		struct FClip
		{
			int32 Hash = 0, Layer = 0;
			float Weight = 0, Time = 0;
		};
		TSharedPtr<const FAnimatorNames> Names;
		uint32 Controller = 0;       // Whose the names below are: what plays it is, by its number
		TArray<FName> Bones, Layers;
		TArray<int32> Parameters;
		TArray<FKey> Keys;           // Each state
		float Speed = 1;
		bool bRootMotion = false;
		FVector3f Moved = FVector3f::ZeroVector;
		FQuat4f Turned = FQuat4f::Identity;
		TArray<float> Values, Weights;
		TArray<FState> States;       // A layer each, then a layer each of those they go to
		TArray<FTransition> Transitions;
		TArray<FTransform> Pose;     // Each bone on its parent. The first is the mesh on its Actor
		bool bDrawn = true;          // Else its mesh stays as it is, and the pose is an older one's
		TArray<FClip> Clips;
	};
}

/** The match's animators, read each frame and shown by their Actors' Purr Animators. */
class FPurrAnimators
{
public:
	struct FShows
	{
		ASimulatedActor* Actor;
		TSharedPtr<Purr::FAnimatorShown> Is;
	};
	/** What a build of the match has, by game.fields' lines of it. */
	void Learn(const purr_unreal_api& Api, purr_unreal_match* Match, TConstArrayView<FString> Lines);
	/** This frame's, before the match's memory goes. The match hears of those whose mesh isn't drawn, which need no pose between ticks. */
	void Read(const purr_unreal_api& Api, purr_unreal_match* Match, TFunctionRef<ASimulatedActor*(uint64, uint64)> ActorOf, TArray<FShows>& Out) const;
	/** ...and shown, once every Actor has its components. */
	static void Show(TConstArrayView<FShows> All);

private:
	struct FList
	{
		uint32 At = 0, Size = 0; // Where a list is, and what an item of it takes
	};
	uint32 Type = PURR_UNREAL_NONE, Local = PURR_UNREAL_NONE; // Animator.Animated, and what this machine has of it
	uint32 SpeedAt = 0, RootMotionAt = 0, MovedAt = 0, TurnedAt = 0, ControllerAt = 0, ControllerSize = 0, UnseenAt = 0;
	FList Values, Weights, Pose, States, Transitions, Parameters, Layers, Bones, Keys, Clips;
	uint32 PoseAt[3] = {}, StateAt[8] = {}, TransitionAt[3] = {}, KeyAt[3] = {}, ClipAt[4] = {};
	TSharedPtr<Purr::FAnimatorNames> Names;
};
