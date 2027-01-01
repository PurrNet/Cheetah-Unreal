#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "PurrCharacterMovement.generated.h"

/** ON(Landed): this Actor's Purr Character Movement came to stand after a fall. */
USTRUCT(BlueprintType)
struct FLanded : public FMatchEvent
{
	GENERATED_BODY()

	/** How fast it fell, in cm/s. */
	UPROPERTY(BlueprintReadOnly, Category = "Landed")
	float Speed = 0;
};

/**
 * Walks, jumps and falls a simulated Actor whose root is a Capsule Collision, as Unreal's Character Movement does and by
 * its names, the same on every machine. Simulated code says where to with AddMovementInput and Jump, and this moves the
 * Actor once each tick, after them.
 */
UCLASS(Blueprintable, ClassGroup = (Purr), meta = (BlueprintSpawnableComponent))
class PURR_API UPurrCharacterMovement : public USimulatedComponent
{
	GENERATED_BODY()

public:
	/** How fast it walks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walking", meta = (ClampMin = 0, Units = "cm/s"))
	float MaxWalkSpeed = 600;
	/** How quickly it comes to that speed: in cm/s, each second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walking", meta = (ClampMin = 0))
	float MaxAcceleration = 2048;
	/** How fast it turns the way it's told, and slows with nothing told. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walking", meta = (ClampMin = 0))
	float GroundFriction = 8;
	/**
	 * How quickly it stops with nothing told, on the ground: in cm/s, each second. Ground Friction slows it besides.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walking", meta = (ClampMin = 0))
	float BrakingDecelerationWalking = 2048;
	/** It walks up a step this high, and down one without falling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walking", meta = (ClampMin = 0, Units = "cm"))
	float MaxStepHeight = 45;
	/** Ground steeper than this is a wall. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Walking", meta = (ClampMin = 0, ClampMax = 90, Units = "deg"))
	float WalkableFloorAngle = 44.765f;

	/** How fast it walks while it crouches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crouching", meta = (ClampMin = 0, Units = "cm/s"))
	float MaxWalkSpeedCrouched = 300;
	/** Half of how tall its capsule is while it crouches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crouching", meta = (ClampMin = 0, Units = "cm"))
	float CrouchedHalfHeight = 40;

	/** How fast it goes up as it jumps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jumping and Falling", meta = (ClampMin = 0, Units = "cm/s"))
	float JumpZVelocity = 420;
	/** How many jumps it has before it lands: 2 jumps once more in the air. Walking off a ledge spends the first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jumping and Falling", meta = (ClampMin = 1))
	int32 JumpMaxCount = 1;
	/** How long Jump held keeps it rising at JumpZVelocity: 0 jumps the same however long it's held. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jumping and Falling", meta = (ClampMin = 0, Units = "s"))
	float JumpMaxHoldTime = 0;
	/** Of the World Settings' gravity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jumping and Falling")
	float GravityScale = 1;
	/** How much of MaxAcceleration it has in the air: 0 is none, 1 all of it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jumping and Falling", meta = (ClampMin = 0, ClampMax = 1))
	float AirControl = 0.05f;
	/** Ground Friction, for the air: 0 is none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jumping and Falling", meta = (ClampMin = 0))
	float FallingLateralFriction = 0;
	/** How quickly it stops with nothing told, in the air: in cm/s, each second. It isn't how fast it falls. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Jumping and Falling", meta = (ClampMin = 0))
	float BrakingDecelerationFalling = 0;

	/** Turns the Actor the way it's told to walk. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rotation")
	bool bOrientRotationToMovement = false;
	/** In degrees a second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Rotation", meta = (ClampMin = 0))
	float RotationRate = 360;

	/** For a side scroller: it never leaves its plane, whatever it's told, meets or stands on. Place it in the plane. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planar Movement")
	bool bConstrainToPlane = false;
	/** The way its plane faces: (0, 1, 0) is the XZ plane, Paper2D's, and (1, 0, 0) the YZ plane. Its Z is passed by, as the
	 * ground holds what walks on it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Planar Movement", meta = (EditCondition = "bConstrainToPlane"))
	FVector PlaneConstraintNormal = FVector(0, 1, 0);

	/** Pushes the bodies of the match it walks into, and presses down on the one it stands on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction")
	bool bEnablePhysicsInteraction = true;
	/** The impulse that starts a body that stands still, in kilogram centimeters a second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction", meta = (ClampMin = 0, EditCondition = "bEnablePhysicsInteraction"))
	float InitialPushForceFactor = 500;
	/** The force it pushes one with that moves, in kilogram centimeters a second squared: 750000 is 7500 newtons. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction", meta = (ClampMin = 0, EditCondition = "bEnablePhysicsInteraction"))
	float PushForceFactor = 750000;
	/** Both are times what the body weighs, so that heavy and light go alike. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction", meta = (EditCondition = "bEnablePhysicsInteraction"))
	bool bPushForceScaledToMass = false;
	/** It pushes at a height of the body's own, PushForcePointZOffsetFactor, and not where its capsule touches it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction", meta = (EditCondition = "bEnablePhysicsInteraction"))
	bool bPushForceUsingZOffset = false;
	/** -1 is the body's bottom, 1 its top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction", meta = (ClampMin = -1, ClampMax = 1, EditCondition = "bEnablePhysicsInteraction"))
	float PushForcePointZOffsetFactor = -0.75f;
	/** In kilograms: how it presses down on a body it stands on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction", meta = (ClampMin = 0, Units = "kg", EditCondition = "bEnablePhysicsInteraction"))
	float Mass = 100;
	/** Of its weight. 0 stands on a body without pressing it down. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Physics Interaction", meta = (EditCondition = "bEnablePhysicsInteraction"))
	float StandingDownwardForceScale = 1;

	/** Goes around the others that have this on, as they do around it. Simulated code turns it on and off with
	 * SetAvoidanceEnabled. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character Movement: Avoidance")
	bool bUseRVOAvoidance = false;
	/** It goes around those as near as this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character Movement: Avoidance", meta = (ClampMin = 0, Units = "cm", EditCondition = "bUseRVOAvoidance"))
	float AvoidanceConsiderationRadius = 500;
	/** How much of going around each other it leaves to the other. With 0.5 on both, each does half. With 1 it goes straight
	 * on, and the others go around it: a player's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character Movement: Avoidance", meta = (ClampMin = 0, ClampMax = 1, EditCondition = "bUseRVOAvoidance"))
	float AvoidanceWeight = 0.5f;
	/** The groups it's in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Character Movement: Avoidance", meta = (EditCondition = "bUseRVOAvoidance"))
	FNavAvoidanceMask AvoidanceGroup = Purr::Groups(1);
	/** It goes around who is in any of these. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Character Movement: Avoidance", meta = (EditCondition = "bUseRVOAvoidance"))
	FNavAvoidanceMask GroupsToAvoid = Purr::Groups(-1);
	/** ...but around nobody who is in any of these. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, Category = "Character Movement: Avoidance", meta = (EditCondition = "bUseRVOAvoidance"))
	FNavAvoidanceMask GroupsToIgnore;

	/** In cm/s. Over the ground, where it stands on something that moves. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah|Character Movement")
	FVector Velocity = FVector(0, 0, 0);
	/** Whether it stands on ground it can walk on. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah|Character Movement")
	bool bOnGround = false;
	/** The jumps since it last stood on the ground. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah|Character Movement")
	int32 JumpCurrentCount = 0;

	/** Walks that way this tick. A Direction shorter than 1 is slower, as a stick held halfway is. Its Z is passed by. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void AddMovementInput(FVector Direction, float Scale = 1);
	/** Jump pressed this tick: it jumps, standing on the ground or in the air with jumps left (JumpMaxCount). Called the ticks
	 * after, Jump is held: it keeps rising up to JumpMaxHoldTime, and lands without jumping again until it's pressed anew. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void Jump();
	/** Crouches from this tick, or from when it lands, until UnCrouch. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void Crouch() { bWantsToCrouch = true; }
	/** Stands up, as soon as there's room over it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void UnCrouch() { bWantsToCrouch = false; }
	/** Throws it: Speed is added to its own, or takes its place where an override is on. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void Launch(FVector Speed, bool bXYOverride = false, bool bZOverride = false);
	/** Stands still from this tick: its Velocity is 0, in the air too. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void StopMovement();
	/** Turns Use RVOAvoidance on or off. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void SetAvoidanceEnabled(bool bEnable) { bUseRVOAvoidance = bEnable; }
	/** The groups it's in. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void SetAvoidanceGroupMask(const FNavAvoidanceMask& GroupMask) { AvoidanceGroup = GroupMask; }
	void SetAvoidanceGroupMask(int32 GroupFlags) { AvoidanceGroup.Packed = GroupFlags; }
	int32 GetAvoidanceGroupMask() const { return AvoidanceGroup.Packed; }
	/** The groups it goes around. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void SetGroupsToAvoidMask(const FNavAvoidanceMask& GroupMask) { GroupsToAvoid = GroupMask; }
	void SetGroupsToAvoidMask(int32 GroupFlags) { GroupsToAvoid.Packed = GroupFlags; }
	int32 GetGroupsToAvoidMask() const { return GroupsToAvoid.Packed; }
	/** The groups it doesn't go around, whatever Groups To Avoid has. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Character Movement")
	void SetGroupsToIgnoreMask(const FNavAvoidanceMask& GroupMask) { GroupsToIgnore = GroupMask; }
	void SetGroupsToIgnoreMask(int32 GroupFlags) { GroupsToIgnore.Packed = GroupFlags; }
	int32 GetGroupsToIgnoreMask() const { return GroupsToIgnore.Packed; }
	/** Whether it stands or walks on the ground. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Character Movement")
	bool IsMovingOnGround() const { return bOnGround; }
	/** Whether it's in the air, by a jump or a fall. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Character Movement")
	bool IsFalling() const { return !bOnGround; }
	/** Whether it's crouched. It stays so after UnCrouch until there's room over it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Character Movement")
	bool IsCrouching() const { return StandingHalfHeight > 0; }
	/** Half the height of its capsule where it stands, which may be crouching now. */
	float StandingOf(float HalfHeight) const { return IsCrouching() ? StandingHalfHeight : HalfHeight; }

	SIMULATE() virtual void Move();

protected:
	/** The speed it goes along the ground at, or through the air, after this tick. Acceleration: the way it's told to go. */
	virtual FVector NextVelocity(FVector Now, FVector Acceleration, float MaxSpeed, float Friction, float Braking) const;

	void Push(bool bBody, FVector Speed);

	/** The normal of the plane it's held to, or zero. */
	FVector AcrossPlane() const { return bConstrainToPlane ? FVector(PlaneConstraintNormal.X, PlaneConstraintNormal.Y, 0).GetSafeNormal() : FVector(0, 0, 0); }

	UPROPERTY()
	FVector Told = FVector(0, 0, 0);
	UPROPERTY()
	bool bJumps = false;
	/** Jump was asked the tick before: asked again, it's held, not pressed. */
	UPROPERTY()
	bool bJumpHeld = false;
	/** How long this jump has been held, or -1 once it was let go. */
	UPROPERTY()
	float JumpHoldTime = -1;
	/** It pushed what's in its way the tick before. */
	UPROPERTY()
	bool bPushing = false;
	/** Of what it stands on, in cm/s: Velocity is measured against it. */
	UPROPERTY()
	FVector FloorVelocity = FVector(0, 0, 0);
	UPROPERTY()
	bool bWantsToCrouch = false;
	/** What its capsule was before it crouched: 0 while it stands. */
	UPROPERTY()
	float StandingHalfHeight = 0;
};
