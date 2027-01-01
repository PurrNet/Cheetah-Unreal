#pragma once

#include "CoreMinimal.h"
#include "Navigation/NavLinkProxy.h"
#include "PurrCharacterMovement.h"
#include "PurrPathFollowing.generated.h"

/** How a move of a Purr Path Following ended. */
UENUM(BlueprintType)
enum class EMoveResult : uint8
{
	/** It came to the goal, or to the end of a path that goes only part of the way there: DidMoveReachGoal says which. */
	Success,
	/** Something was in its way, and it got nowhere for a while. */
	Blocked,
	/** StopMovement stopped it, or a move to another goal. */
	Aborted,
	/** There's no ground under it, or no way there. */
	Invalid
};

/** What came of asking for a move. */
UENUM(BlueprintType)
enum class EMoveRequestResult : uint8
{
	/** It isn't going: there's no goal, no ground under it, or no way there. */
	Failed,
	AlreadyAtGoal,
	RequestSuccessful
};

/** What a Purr Path Following is doing. */
UENUM(BlueprintType)
enum class EMoveStatus : uint8 { Idle, Paused, Moving };

/** ON(MoveCompleted): this Actor's Purr Path Following is done with a move. */
USTRUCT(BlueprintType)
struct FMoveCompleted : public FMatchEvent
{
	GENERATED_BODY()

	/** How the move ended. */
	UPROPERTY(BlueprintReadOnly, Category = "Move Completed")
	EMoveResult Result = EMoveResult::Success;
};

/**
 * ON(SmartLinkReached): this Actor's path goes over a smart link, and it's where that begins. What it does there is this
 * method's to say, as to be launched at the other end:
 *
 *     FVector Speed;
 *     if (UGameplayStatics::SuggestProjectileVelocity_CustomArc(this, Speed, GetActorLocation(), Link.Destination))
 *         Movement->Launch(Speed, true, true);
 *
 * It goes on along its path by itself once it's across. Where no method hears it, the Actor walks straight to the other end.
 */
USTRUCT(BlueprintType)
struct FSmartLinkReached : public FMatchEvent
{
	GENERATED_BODY()

	/** The level's Nav Link Proxy, or none where the smart link is a component of another Actor's. */
	UPROPERTY(BlueprintReadOnly, Category = "Smart Link Reached")
	TObjectPtr<ANavLinkProxy> Link;
	/** Whose link it is: the Nav Link Proxy, or the Actor that has the component. */
	UPROPERTY(BlueprintReadOnly, Category = "Smart Link Reached")
	TObjectPtr<AActor> Actor;
	/** Where this Actor's own location is once it stands at the other end. */
	UPROPERTY(BlueprintReadOnly, Category = "Smart Link Reached")
	FVector Destination = FVector(0, 0, 0);
};

/**
 * Finds the way for a simulated Actor and walks its Purr Character Movement along it, as an AI Controller does and by its
 * names, the same on every machine: Path->MoveToActor(Target, 150). It walks the ground that the level's Nav Mesh Bounds
 * Volumes have made in the editor, and what code gives an Actor with FMatchNavigation::SetGround. From one part of that to
 * another it goes over the level's Nav Link Proxies, its Nav Link components and the links that were made with the ground.
 *
 * The path is found as it's asked for, so the next line can read it. It can be asked each tick: to the goal it already goes
 * to it goes on, and ON(MoveCompleted) hears of it once.
 */
UCLASS(Blueprintable, ClassGroup = (Purr), meta = (BlueprintSpawnableComponent))
class PURR_API UPurrPathFollowing : public USimulatedComponent
{
	GENERATED_BODY()

public:
	/** How near a goal is near enough, where a move doesn't say: from its capsule's edge to the goal's. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path Following", meta = (ClampMin = 0, Units = "cm"))
	float AcceptanceRadius = 5;
	/** Where there's no way to the goal, it goes as near as it can. Off, such a move fails. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path Following")
	bool bAllowPartialPath = true;
	/**
	 * Whose ground it walks from the next move on, by its name in Project Settings > Navigation System > Agents. None is the one
	 * its capsule fits, as Unreal's AI has it: the smallest agent that's no smaller.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Path Following")
	FName Agent;
	/** A bit for each area it may walk: AreaMask = ~FMatchNavigation::MaskOf(UNavArea_Obstacle::StaticClass()) is all but one. */
	UPROPERTY(BlueprintReadWrite, Category = "Path Following")
	int32 AreaMask = -1;

	/** Ends a move as Blocked that has got nowhere for a while. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block Detection")
	bool bUseBlockDetection = true;
	/** It got nowhere where it stayed within this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block Detection", meta = (ClampMin = 0, Units = "cm", EditCondition = "bUseBlockDetection"))
	float BlockDetectionDistance = 10;
	/** How long a while is. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Block Detection", meta = (ClampMin = 0, Units = "s", EditCondition = "bUseBlockDetection"))
	float BlockDetectionTime = 5;

	/** The Actor it goes to, or went to last. None where that's a place. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah|Path Following")
	TObjectPtr<AActor> GoalActor;
	/** Where it goes, or went last. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah|Path Following")
	FVector GoalLocation = FVector(0, 0, 0);

	/**
	 * Goes to an Actor, and after it where that moves, until it's within Radius of it: below 0 is the Acceptance Radius.
	 * Between their capsules' edges, or with bStopOnOverlap off from its own middle to the other's edge. Without
	 * bUsePathfinding it goes straight there.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Path Following")
	EMoveRequestResult MoveToActor(AActor* Goal, float Radius = -1, bool bStopOnOverlap = true, bool bUsePathfinding = true);
	/** Goes to a place: the ground nearest Dest. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Path Following")
	EMoveRequestResult MoveToLocation(FVector Dest, float Radius = -1, bool bStopOnOverlap = true, bool bUsePathfinding = true);
	/** Ends the move, which is Aborted, and stands still. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Path Following")
	void StopMovement();
	/** Stands still until ResumeMove, or a move to another goal. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Path Following")
	void PauseMove();
	/** Goes on with the move PauseMove held. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Path Following")
	void ResumeMove();

	/** Whether it's on its way, holds, or has nowhere to go. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Path Following")
	EMoveStatus GetMoveStatus() const { return Status; }
	/** Whether its path goes only part of the way to the goal. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Path Following")
	bool HasPartialPath() const { return Status != EMoveStatus::Idle && bPartial; }
	/** Whether the last move came to its goal, and not only to the end of a path that goes part of the way. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Path Following")
	bool DidMoveReachGoal() const { return Status == EMoveStatus::Idle && bReachedGoal; }
	/** The corner of its path it walks to now, on the ground, or (0, 0, 0) where it isn't moving. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Path Following")
	FVector GetImmediateMoveDestination() const { return Status == EMoveStatus::Moving ? Next : FVector(0, 0, 0); }
	/** Whether it's on a link now, on its way from where that begins to the other end. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Path Following")
	bool IsCurrentSegmentNavigationLink() const { return Status == EMoveStatus::Moving && Way.IsOnLink(); }
	/** Its path, on the ground: what's left of it is from the one GetImmediateMoveDestination gives. Empty with nowhere to go. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Path Following")
	TArray<FVector> GetPathPoints() const { return Way.Points(Status != EMoveStatus::Idle && bFindsPath); }

	/** After what tells it where to, and before the walk. */
	SIMULATE(Before = UPurrCharacterMovement::Move) virtual void Follow();

protected:
	EMoveRequestResult Request(AActor* To, FVector At, float Radius, bool bStopOnOverlap, bool bUsePathfinding);
	/** Takes the path on from where it stands now: false where there's no way. */
	bool Head(FVector Feet);
	/** Steers it to where a link ends as it falls. */
	void FallTo(FVector To, FVector Feet);
	bool HasReached(FVector Feet) const;
	/** Whether someone whose feet are there would be within the radius of a place. */
	bool IsWithin(FVector Feet, FVector Of, float Radius, bool bGoal) const;
	void Finish(EMoveResult Result, bool bStops);
	/** Where an Actor's feet are: its place, where it has no capsule. */
	FVector FeetOf(const AActor* Actor) const;
	/** How far it walks in a tick. */
	float StepOf() const;

	UPROPERTY()
	TObjectPtr<UPurrCharacterMovement> Movement;
	UPROPERTY()
	FPurrWay Way;
	UPROPERTY()
	EMoveStatus Status = EMoveStatus::Idle;
	UPROPERTY()
	FVector Next = FVector(0, 0, 0);
	/** The move's own. */
	UPROPERTY()
	float Near = 0;
	UPROPERTY()
	bool bOverlaps = true;
	UPROPERTY()
	bool bFindsPath = true;
	UPROPERTY()
	bool bPartial = false;
	UPROPERTY()
	bool bReachedGoal = false;
	/** The tick it was last asked in, and how that move ended: asked the same tick after tick, it says so once. */
	UPROPERTY()
	int32 AskedAt = -2;
	UPROPERTY()
	EMoveResult Last = EMoveResult::Aborted;
	/** Where it stood as the block detection last looked, on its ground, and since when it hasn't left there. */
	UPROPERTY()
	FVector StoodAt = FVector(0, 0, 0);
	UPROPERTY()
	float StoodFor = 0;
};
