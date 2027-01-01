#include "PurrCharacterMovement.h"

void UPurrCharacterMovement::AddMovementInput(FVector Direction, float Scale)
{
	Told += FVector(Direction.X, Direction.Y, 0) * Scale;
}

void UPurrCharacterMovement::Jump()
{
	bJumps = true;
}

void UPurrCharacterMovement::Launch(FVector Speed, bool bXYOverride, bool bZOverride)
{
	Velocity = FVector(bXYOverride ? Speed.X : Velocity.X + Speed.X, bXYOverride ? Speed.Y : Velocity.Y + Speed.Y, bZOverride ? Speed.Z : Velocity.Z + Speed.Z);
	if (Velocity.Z > 0) bOnGround = false;
}

void UPurrCharacterMovement::StopMovement()
{
	Velocity = FVector(0, 0, 0);
}

// As UCharacterMovementComponent::CalcVelocity and ApplyVelocityBraking
FVector UPurrCharacterMovement::NextVelocity(FVector Now, FVector Acceleration, float MaxSpeed, float Friction, float Braking) const
{
	const float Delta = Match::DeltaTime();
	const float Speed = Now.Size();
	FVector Next = Now;
	if (Acceleration.IsZero() || Speed > MaxSpeed * 1.01f)
	{
		if (Speed > 0)
		{
			Next = Now - (Now * (Friction * 2) + Now / Speed * Braking) * Delta;
			// No slower than the most it may go, where it's told to go on that way
			if (!Acceleration.IsZero() && Next.Size() < MaxSpeed && FVector::DotProduct(Acceleration, Now) > 0) Next = Now / Speed * MaxSpeed;
			if (FVector::DotProduct(Next, Now) <= 0 || (Acceleration.IsZero() && Next.Size() < 10 && Friction + Braking > 0)) Next = FVector(0, 0, 0);
		}
	}
	else Next = Now - (Now - Acceleration.GetSafeNormal() * Speed) * FMath::Min(Delta * Friction, 1.0f);
	if (!Acceleration.IsZero())
	{
		const float Most = FMath::Max(MaxSpeed, Next.Size());
		Next += Acceleration * Delta;
		const float Now2 = Next.Size();
		if (Now2 > Most) Next = Next / Now2 * Most;
	}
	return Next;
}

// As UCharacterMovementComponent::ApplyImpactPhysicsForces, but that what the first impulse hardly moves has the force from
// the next tick on, where Unreal's asks whether the body moves: friction may have stopped it by then
void UPurrCharacterMovement::Push(bool bBody, FVector Speed)
{
	if (!bBody || !bEnablePhysicsInteraction)
	{
		bPushing = false;
		return;
	}
	Purr::PushBeside(Speed.GetSafeNormal(), bPushing, InitialPushForceFactor, PushForceFactor, bPushForceScaledToMass, bPushForceUsingZOffset, PushForcePointZOffsetFactor);
	bPushing = true;
}

void UPurrCharacterMovement::Move()
{
	const float Delta = Match::DeltaTime();
	if (Delta <= 0) // The match is paused: it stays as it is, and what it's told meanwhile isn't kept for later
	{
		Told = FVector(0, 0, 0);
		bJumps = false;
		return;
	}
	// As UMovementComponent::ConstrainDirectionToPlane, of all that moves it
	const FVector Across = AcrossPlane();
	Told = FVector::VectorPlaneProject(Told, Across);
	const float Length = Told.Size();
	const FVector Way = Length > 1 ? Told / Length : Told;
	const FVector Acceleration = Way * MaxAcceleration;
	if (bWantsToCrouch && bOnGround && !IsCrouching())
	{
		const float Stands = Match::CapsuleHalfHeight();
		if (CrouchedHalfHeight < Stands && Match::SetCapsuleHalfHeight(CrouchedHalfHeight)) StandingHalfHeight = Stands;
	}
	else if (!bWantsToCrouch && IsCrouching() && Match::SetCapsuleHalfHeight(StandingHalfHeight)) StandingHalfHeight = 0;
	const float MaxSpeed = (IsCrouching() && bOnGround ? MaxWalkSpeedCrouched : MaxWalkSpeed) * (Length > 0 && Length < 1 ? Length : 1.0f);
	// As ACharacter's CheckJumpInput: a press jumps while it has jumps left, and holding it keeps it rising for a while
	if (bJumps && !bJumpHeld && !IsCrouching())
	{
		if (!bOnGround && JumpCurrentCount == 0) JumpCurrentCount = 1; // It walked off: the first jump is spent
		if (JumpCurrentCount < JumpMaxCount)
		{
			Velocity.Z = FMath::Max(Velocity.Z, JumpZVelocity);
			bOnGround = false;
			JumpCurrentCount++;
			JumpHoldTime = 0;
		}
	}
	else if (bJumps && JumpHoldTime >= 0 && !bOnGround)
	{
		JumpHoldTime += Delta;
		if (JumpHoldTime < JumpMaxHoldTime) Velocity.Z = FMath::Max(Velocity.Z, JumpZVelocity);
	}
	if (!bJumps) JumpHoldTime = -1;
	bJumpHeld = bJumps;
	if (!bOnGround) // It takes the speed of what it stood on along
	{
		Velocity += FloorVelocity;
		FloorVelocity = FVector(0, 0, 0);
	}
	Velocity = FVector::VectorPlaneProject(Velocity, Across);
	Told = FVector(0, 0, 0);
	bJumps = false;

	const FVector From = GetOwner()->GetActorLocation();
	const FVector Flat = FVector(Velocity.X, Velocity.Y, 0);
	if (bOnGround)
	{
		// As UCharacterMovementComponent::CalcAvoidanceVelocity: past those it would meet, and never faster than it was going to
		const FVector Next = Purr::GoAround(NextVelocity(Flat, Acceleration, MaxSpeed, GroundFriction, BrakingDecelerationWalking), Across, bUseRVOAvoidance ? AvoidanceWeight : 1.0f);
		// Down as far as a step, so that it keeps to ground that falls away
		FCapsuleMove Met = Match::MoveCapsule(FVector(Next.X * Delta, Next.Y * Delta, -MaxStepHeight), MaxStepHeight, WalkableFloorAngle, Across);
		if (!Met.bFloor) // Off a ledge
		{
			GetOwner()->SetActorLocation(From);
			Met = Match::MoveCapsule(FVector(Next.X * Delta, Next.Y * Delta, 0), 0, WalkableFloorAngle, Across);
			bOnGround = false;
		}
		Velocity = Next;
		const FVector Went = (GetOwner()->GetActorLocation() - From) / Delta;
		Push(Met.bSimulatingPhysics, Next);
		if (Met.bSide) Velocity = FVector(Went.X, Went.Y, 0);
		if (bOnGround)
		{
			// Past what's in the way sideways and over it. What it stands on is still where the last step left it, so going
			// down with it isn't asked of the collision
			// Under a time scale a floor goes its whole way in the ticks with the physics step, and keeps its speed between them
			const FVector Rides = FVector::VectorPlaneProject(Purr::FloorMotion(bEnablePhysicsInteraction ? Mass * StandingDownwardForceScale : 0.0f, Across, false), Across);
			if (Purr::StepsNow()) FloorVelocity = Rides / Match::FixedDeltaTime();
			if (!Rides.IsZero())
			{
				Match::MoveCapsule(FVector(Rides.X, Rides.Y, FMath::Max(Rides.Z, 0.0f)), 0, WalkableFloorAngle, Across);
				if (Rides.Z < 0) GetOwner()->AddActorWorldOffset(FVector(0, 0, Rides.Z));
			}
		}
	}
	else
	{
		const FVector Next = NextVelocity(Flat, Acceleration * AirControl, MaxSpeed, FallingLateralFriction, BrakingDecelerationFalling);
		const float Fall = FMath::Max(Velocity.Z + Match::GravityZ() * GravityScale * Delta, -4000.0f);
		const float Falls = (Velocity.Z + Fall) * 0.5f;
		const FCapsuleMove Met = Match::MoveCapsule(FVector(Next.X * Delta, Next.Y * Delta, Falls * Delta), 0, WalkableFloorAngle, Across);
		const FVector Went = (GetOwner()->GetActorLocation() - From) / Delta;
		Push(Met.bSimulatingPhysics, Next);
		// Ground too steep to stand on, or an edge over its round head, pushes it off its way along its normal: it keeps the
		// speed it has along that
		const FVector Off = Went - FVector(Next.X, Next.Y, Falls);
		const bool bSlides = Met.bSide && !Met.bFloor && (Fall < 0 ? Off.Z > 1 : Off.Z < -1);
		if (bSlides) Velocity = FVector::VectorPlaneProject(FVector(Next.X, Next.Y, Fall), Off.GetSafeNormal());
		else Velocity = Met.bSide ? FVector(Went.X, Went.Y, Fall) : FVector(Next.X, Next.Y, Fall);
		if (Met.bCeiling && !bSlides && Fall > 0) Velocity.Z = 0;
		bool bLands = Met.bFloor && Fall <= 0;
		if (Fall > 0 && Met.bSide) // It stands on a ledge's edge as soon as its round feet are over it, still going up
		{
			const FVector At = GetOwner()->GetActorLocation();
			bLands = Match::MoveCapsule(FVector(0, 0, -1), 0, WalkableFloorAngle, Across).bFloor;
			if (bLands) Velocity = Next;
			else GetOwner()->SetActorLocation(At);
		}
		if (bLands && Purr::StepsNow()) // When the floor's own speed is known
		{
			bOnGround = true;
			JumpCurrentCount = 0;
			JumpHoldTime = -1;
			FloorVelocity = FVector::VectorPlaneProject(Purr::FloorMotion(0, Across, true), Across) / Match::FixedDeltaTime();
			Velocity = FVector(Velocity.X - FloorVelocity.X, Velocity.Y - FloorVelocity.Y, 0);
			GetOwner()->Send(FLanded{.Speed = FMath::Max(-Fall, 0.0f)});
		}
	}

	if (bOrientRotationToMovement && Length > 0)
	{
		const FVector Faces = GetOwner()->GetActorForwardVector();
		const float Turn = FMath::RadiansToDegrees(FMath::Atan2(Faces.X * Way.Y - Faces.Y * Way.X, Faces.X * Way.X + Faces.Y * Way.Y));
		GetOwner()->AddActorWorldRotation(FRotator(0, FMath::Clamp(Turn, -RotationRate * Delta, RotationRate * Delta), 0));
	}
}
