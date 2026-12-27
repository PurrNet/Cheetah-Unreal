<!-- Written by the framework's docs tool from its shared page vr.md: edit that page and write it again, not this file. -->

# VR: a headset and hands

A headset and two hands are a player's input, like a stick or a button: the player's machine says where they are, and the
match hands them to the objects that player owns. Hold each in a `TrackedTransform`, a position and a rotation that are
sent small and that other players see move smoothly.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "VrAvatar.generated.h"

USTRUCT(BlueprintType)
struct FVrInput : public FMatchInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite) FTrackedTransform Head;           // where each is in the play area, and how it's turned
	UPROPERTY(BlueprintReadWrite) FTrackedTransform LeftHand;
	UPROPERTY(BlueprintReadWrite) FTrackedTransform RightHand;
	UPROPERTY(BlueprintReadWrite) FVector2D Stick = FVector2D::ZeroVector;      // X walks forward, Y to the right
	UPROPERTY(BlueprintReadWrite) float Turn = 0;                               // turns the body
};

UCLASS()
class AVrAvatar : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(meta = (Position)) FVector HeadAt = FVector::ZeroVector;          // the match's
	UPROPERTY(meta = (Position)) FVector LeftAt = FVector::ZeroVector;
	UPROPERTY(meta = (Position)) FVector RightAt = FVector::ZeroVector;
	UPROPERTY(meta = (Rotation)) FQuat HeadTurn = FQuat::Identity;
	UPROPERTY(meta = (Rotation)) FQuat LeftTurn = FQuat::Identity;
	UPROPERTY(meta = (Rotation)) FQuat RightTurn = FQuat::Identity;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Head;                // the models other players see
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> LeftHand;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> RightHand;

	AVrAvatar();
	virtual void Tick(float DeltaSeconds) override;                             // this machine, every frame

	SIMULATE(WithOwner) void Follow(const FVrInput& In);                        // the owner's, on every machine
};
```

## Tell the match where they are

Each frame, a script of your own reads the headset and the hands and sets the input
([Input from your own script](input.md#input-from-your-own-script)).

This one is an Actor with the camera and the two motion controllers under its root:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "VrRig.generated.h"

UCLASS()
class AVrRig : public AActor                                                    // plain Unreal, every frame
{
	GENERATED_BODY()

public:
	static inline TWeakObjectPtr<AVrRig> Current;
	UPROPERTY(BlueprintReadWrite) TObjectPtr<USceneComponent> Head;             // the camera
	UPROPERTY(BlueprintReadWrite) TObjectPtr<USceneComponent> LeftHand;         // the motion controllers
	UPROPERTY(BlueprintReadWrite) TObjectPtr<USceneComponent> RightHand;
	UPROPERTY(BlueprintReadWrite) FVector2D Stick = FVector2D::ZeroVector;      // from your Input Actions
	UPROPERTY(BlueprintReadWrite) float Turn = 0;

	AVrRig() { PrimaryActorTick.bCanEverTick = true; }
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
};
```

Its `Tick` reads them:

```cpp
#include "VrRig.h"

#include "Components/SceneComponent.h"
#include "VrAvatar.h"

void AVrRig::BeginPlay()
{
	Super::BeginPlay();
	Current = this;
}

void AVrRig::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!Head || !LeftHand || !RightHand) return;
	FVrInput In;
	In.Head = FTrackedTransform(Head->GetRelativeTransform());
	In.LeftHand = FTrackedTransform(LeftHand->GetRelativeTransform());
	In.RightHand = FTrackedTransform(RightHand->GetRelativeTransform());
	In.Stick = Stick;
	In.Turn = Turn;
	Session::SetInput(In);
}
```

**Set where they are in the play area, not in the world.** The match knows where the player's body is, and moves it by
the stick, a teleport or a push. A hand set in the world would be where the body was when it was sent, so it would trail
behind a player who walks.

## Move the body and its hands

The avatar walks where the head looks and keeps where its head and hands are, for everyone to see:

```cpp
#include "VrAvatar.h"

#include "Components/SceneComponent.h"
#include "VrRig.h"

AVrAvatar::AVrAvatar()
{
	Head = CreateDefaultSubobject<USceneComponent>(TEXT("Head"));
	LeftHand = CreateDefaultSubobject<USceneComponent>(TEXT("LeftHand"));
	RightHand = CreateDefaultSubobject<USceneComponent>(TEXT("RightHand"));
	Head->SetupAttachment(RootComponent);
	LeftHand->SetupAttachment(RootComponent);
	RightHand->SetupAttachment(RootComponent);
}

void AVrAvatar::Follow(const FVrInput& In)
{
	AddActorWorldRotation(FRotator(0, In.Turn * 90 * Match::DeltaTime(), 0));
	FVector Walk = GetActorQuat().RotateVector(In.Head.Rotation.RotateVector(FVector(In.Stick.X, In.Stick.Y, 0)));
	Walk.Z = 0;
	AddActorWorldOffset(Walk * 200 * Match::DeltaTime());

	HeadAt = In.Head.Location;
	HeadTurn = In.Head.Rotation;
	LeftAt = In.LeftHand.Location;
	LeftTurn = In.LeftHand.Rotation;
	RightAt = In.RightHand.Location;
	RightTurn = In.RightHand.Rotation;
}

void AVrAvatar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Head->SetHiddenInGame(IsOwner(), true);
	LeftHand->SetHiddenInGame(IsOwner(), true);
	RightHand->SetHiddenInGame(IsOwner(), true);
	if (IsOwner())                                                              // you: only where your play area is
	{
		if (AVrRig* Rig = AVrRig::Current.Get()) Rig->SetActorLocationAndRotation(GetActorLocation(), GetActorRotation());
		return;
	}
	Head->SetRelativeLocationAndRotation(HeadAt, HeadTurn);
	LeftHand->SetRelativeLocationAndRotation(LeftAt, LeftTurn);
	RightHand->SetRelativeLocationAndRotation(RightAt, RightTurn);
}
```

## Draw your own hands from the headset

Your own hands are drawn from the headset, never from the match. A tick is some 16 ms and the headset draws every 8 to 14,
so hands drawn from the match would lag behind the ones you feel. Put your hand models under the rig's controllers, as
above: they move with your hands every frame, and the avatar only says where the play area is.

The match still has your hands, a tick later. What they do is decided there: what a hand grabs, hits or pushes is the
match's, tested against `leftHand` and `rightHand` in simulated code, so everyone agrees on it.

## What is sent

- **Its position is a tenth of a millimetre and its rotation about a hundredth of a degree.** The match has the rounded
  values on every machine, yours too. A headset and two hands in use take about a third of what the same values take
  as plain vectors and quaternions.
- **On a bad connection it stays where it was last known.** It never goes back to its default as other fields do, so it
  needs no absolute mark. A guess of another player's follows its motion for a moment first and then comes to rest, so a
  moving hand slows down instead of stopping dead.
- **What needn't be exact can be sent coarser**, in metres a step from 0.0001 to 0.1. Its rotation is rounded more too:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Body.generated.h"

USTRUCT(BlueprintType)
struct FBodyInput : public FMatchInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, meta = (Precision = 0.001)) FTrackedTransform Hips;   // a millimetre
};

UCLASS()
class ABody : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(meta = (Position)) FVector HipsAt = FVector::ZeroVector;

	SIMULATE(WithOwner) void Follow(const FBodyInput& In) { HipsAt = In.Hips.Location; }
};
```

## What to know

- **A teleport or a snap turn is a press, not a stick.** Send it as a [command](commands.md), or as a bool that a guess
  lets go of at once.
- **The body turns about the middle of the play area.** A player who stands away from it swings around. To turn them where
  they stand, move the body back by as much as the turn moved the head.
- **The hands come from the player's machine**, so a cheater can put them anywhere. Where a hand reaches something that
  matters, check in the match how far it is from the head ([What a cheater can send](input.md#what-a-cheater-can-send)).
- **Anything tracked is the same**: a phone, a gun, a tracker on a foot. Give each a `TrackedTransform`.
