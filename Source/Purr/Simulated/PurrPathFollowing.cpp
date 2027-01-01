#include "PurrPathFollowing.h"

EMoveRequestResult UPurrPathFollowing::MoveToActor(AActor* Goal, float Radius, bool bStopOnOverlap, bool bUsePathfinding)
{
	if (!IsValid(Goal))
	{
		StopMovement();
		return EMoveRequestResult::Failed;
	}
	return Request(Goal, FeetOf(Goal), Radius, bStopOnOverlap, bUsePathfinding);
}

EMoveRequestResult UPurrPathFollowing::MoveToLocation(FVector Dest, float Radius, bool bStopOnOverlap, bool bUsePathfinding)
{
	return Request(nullptr, Dest, Radius, bStopOnOverlap, bUsePathfinding);
}

EMoveRequestResult UPurrPathFollowing::Request(AActor* To, FVector At, float Radius, bool bStopOnOverlap, bool bUsePathfinding)
{
	// Asked tick after tick for the same goal, it's one move
	const bool bSame = To == GoalActor && (To || At == GoalLocation) && (Status != EMoveStatus::Idle || AskedAt >= Match::Tick() - 1);
	AskedAt = Match::Tick();
	if (!bSame && Status != EMoveStatus::Idle) Finish(EMoveResult::Aborted, false);
	GoalActor = To;
	GoalLocation = At;
	Near = Radius < 0 ? AcceptanceRadius : Radius;
	bOverlaps = bStopOnOverlap;
	bFindsPath = bUsePathfinding;
	if (Status != EMoveStatus::Idle) return EMoveRequestResult::RequestSuccessful;

	bReachedGoal = false;
	bPartial = false;
	StoodFor = 0;
	const FVector Own = Purr::CapsuleOf(GetOwner());
	Way.WalksFor(Agent, Own.X, Movement->StandingOf(Own.Y) * 2);
	Way.Sends(At);
	Way.SetsOff(!bSame, Movement->IsMovingOnGround());
	const FVector Feet = FeetOf(GetOwner());
	if (!Head(Feet))
	{
		if (!bSame || Last != EMoveResult::Invalid)
		{
			if (!bPartial) Purr::SayNoWay(Way.Type, AreaMask, Feet, At);
			Finish(EMoveResult::Invalid, false);
		}
		return EMoveRequestResult::Failed;
	}
	if (HasReached(Feet))
	{
		if (!bSame || Last != EMoveResult::Success) Finish(EMoveResult::Success, false);
		bReachedGoal = !bPartial;
		return EMoveRequestResult::AlreadyAtGoal;
	}
	Status = EMoveStatus::Moving;
	return EMoveRequestResult::RequestSuccessful;
}

void UPurrPathFollowing::StopMovement()
{
	if (Status != EMoveStatus::Idle) Finish(EMoveResult::Aborted, true);
}

void UPurrPathFollowing::PauseMove()
{
	if (Status != EMoveStatus::Moving) return;
	Status = EMoveStatus::Paused;
	Movement->Velocity = FVector(0, 0, Movement->Velocity.Z);
}

void UPurrPathFollowing::ResumeMove()
{
	if (Status != EMoveStatus::Paused) return;
	Status = EMoveStatus::Moving;
	StoodFor = 0;
}

void UPurrPathFollowing::Finish(EMoveResult Result, bool bStops)
{
	Status = EMoveStatus::Idle;
	Last = Result;
	bReachedGoal = Result == EMoveResult::Success && !bPartial;
	if (bStops) Movement->Velocity = FVector(0, 0, Movement->Velocity.Z); // At once, as Unreal's stands still at its goal
	GetOwner()->Send(FMoveCompleted{.Result = Result});
}

void UPurrPathFollowing::Follow()
{
	const float Delta = Match::DeltaTime();
	if (Status != EMoveStatus::Moving || Delta <= 0) return;
	if (IsValid(GoalActor)) // Gone, it goes to where that was
	{
		GoalLocation = FeetOf(GoalActor);
		Way.Sends(GoalLocation);
	}
	const FVector Feet = FeetOf(GetOwner());
	const bool bWalks = Movement->IsMovingOnGround();
	if (bWalks && !Head(Feet)) // In the air it keeps to the corner it went for
	{
		Finish(EMoveResult::Invalid, true);
		return;
	}
	if (Way.IsOnLink() && !bWalks && !Head(Feet)) // ...but over a link, whose other end may move or be left behind
	{
		Finish(EMoveResult::Invalid, true);
		return;
	}
	if (Way.IsOnLink()) Way.TellsOfLink(GetOwner(), Purr::CapsuleOf(GetOwner()).Z);
	if (HasReached(Feet))
	{
		Finish(EMoveResult::Success, true);
		return;
	}
	const FVector At = bFindsPath ? Way.StandsAt() : Feet; // On its ground, which may go somewhere itself
	if (!bWalks || FVector::DistSquared(At, StoodAt) > BlockDetectionDistance * BlockDetectionDistance)
	{
		StoodAt = At;
		StoodFor = 0;
	}
	else StoodFor += Delta;
	if (bUseBlockDetection && StoodFor >= BlockDetectionTime)
	{
		Finish(EMoveResult::Blocked, true);
		return;
	}
	if (Way.IsOnLink() && !bWalks)
	{
		FallTo(Next, Feet);
		return;
	}
	const FVector To = FVector(Next.X - Feet.X, Next.Y - Feet.Y, 0);
	const float Far = To.Size(), Step = StepOf();
	const bool bLast = !bFindsPath || Way.LeftPastNext() <= 0;
	if (Far > 0) Movement->AddMovementInput(To / Far, bLast && Far < Step ? Far / Step : 1.0f);
}

// As UCharacterMovementComponent::PerformAirControlForPathFollowing: on its way down it goes no further than over the end
void UPurrPathFollowing::FallTo(FVector To, FVector Feet)
{
	const FVector Fall = FVector(0, 0, Movement->Velocity.Z), Flat = Movement->Velocity - Fall;
	const FVector Goes = ((To - Feet) / Match::DeltaTime()).GetClampedToMaxSize(Movement->MaxWalkSpeed);
	if (Fall.Z >= 0 || Goes.Z >= 0 || Flat.IsZero()) return;
	const float Aside = Goes.Size2D(), Along = FVector::DotProduct(Movement->Velocity, Goes);
	if (Aside < 1.5f * Purr::CapsuleOf(GetOwner()).X)
	{
		Movement->Velocity = Fall;
		return;
	}
	if (Along < 0) Movement->Velocity = Flat * FMath::Max(0.2f - Match::DeltaTime(), 0.0f) + Fall;
	const bool bBrakes = Aside < 0.5f * FMath::Abs(Goes.Z) && Along > 0.5f * Aside * Aside;
	Movement->AddMovementInput(Goes.GetSafeNormal(), bBrakes ? -1.0f : 1.0f);
}

bool UPurrPathFollowing::Head(FVector Feet)
{
	if (!bFindsPath)
	{
		Next = GoalLocation;
		return true;
	}
	const FVector Own = Purr::CapsuleOf(GetOwner());
	Way.WalksOver(AreaMask);
	if (!Way.Heads(Feet, Own.Y * 2, Own.X, Movement->IsMovingOnGround())) return false;
	Next = Way.NextPoint();
	if (Way.IsOnLink() && !Way.IsFound()) return true; // It's across before it knows where from there
	bPartial = Way.Route.Status != EPathStatus::Complete || !IsWithin(Way.LastPoint(), Way.Goal(), Near, true); // The goal may be far off the ground
	return !bPartial || bAllowPartialPath;
}

// As UPathFollowingComponent::HasReachedDestination: only as near along its path, and not through a wall
bool UPurrPathFollowing::HasReached(FVector Feet) const
{
	if (!bFindsPath) return IsWithin(Feet, GoalLocation, Near, true);
	if (!bPartial) return Way.LeftPastNext() <= Near && IsWithin(Feet, Way.Goal(), Near, true);
	const FVector End = Way.LastPoint();
	const float Rest = FMath::Max(Near - float(FVector::Dist(End, Way.Goal())), AcceptanceRadius);
	return Way.LeftPastNext() <= Rest && IsWithin(Feet, End, Rest, false);
}

bool UPurrPathFollowing::IsWithin(FVector Feet, FVector Of, float Radius, bool bGoal) const
{
	const FVector Own = Purr::CapsuleOf(GetOwner());
	const FVector Its = bGoal && IsValid(GoalActor) ? Purr::CapsuleOf(GoalActor) : FVector(0, 0, 0);
	const float Reach = FMath::Max(Radius + (bOverlaps ? Own.X * 1.1f : 0.0f) + Its.X, StepOf() * 0.5f); // It passes by nothing it goes to in a tick
	return FVector::DistSquared2D(Feet, Of) <= Reach * Reach && FMath::Abs(Feet.Z - Of.Z) <= Its.Y + Own.Y * 1.05f;
}

FVector UPurrPathFollowing::FeetOf(const AActor* Actor) const
{
	return Actor->GetActorLocation() - FVector(0, 0, Purr::CapsuleOf(Actor).Z);
}

float UPurrPathFollowing::StepOf() const
{
	return (Movement->IsCrouching() ? Movement->MaxWalkSpeedCrouched : Movement->MaxWalkSpeed) * Match::DeltaTime();
}
