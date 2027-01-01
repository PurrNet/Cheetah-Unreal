#include "PurrJoints.h"

#include "Algo/Find.h"
#include "Chaos/ChaosConstraintSettings.h"
#include "Components/PrimitiveComponent.h"
#include "EngineUtils.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrModule.h"
#include "PurrText.h"
#include "PurrWheel.h"
#include "Simulated.h"

using namespace PurrText;

namespace
{
	const TCHAR* Nth(int32 k)
	{
		return k ? TEXT("B") : TEXT("A");
	}

	// The level's Actors whose class isn't simulated that are bodies of the match, while its joints are written
	const TSet<const AActor*>* Plain = nullptr;

	// The Actor of the match its first end is of, or its second (1), or null for the world: what an Actor is attached to moves it
	const AActor* End(const UPhysicsConstraintComponent* Of, int32 Which)
	{
		UPrimitiveComponent* Given[2] = {}; // As a constructor's SetConstrainedComponents has it, which Details doesn't show
		FName Bones[2];
		const_cast<UPhysicsConstraintComponent*>(Of)->GetConstrainedComponents(Given[0], Bones[0], Given[1], Bones[1]);
		const AActor* Named = Which ? Of->ConstraintActor2 : Of->ConstraintActor1;
		const FName Part = Which ? Of->ComponentName2.ComponentName : Of->ComponentName1.ComponentName;
		const AActor* Is = Given[Which] ? Given[Which]->GetOwner() : Named ? Named : Part.IsNone() ? nullptr : Of->GetOwner();
		while (Is && !Is->IsA<ASimulatedActor>() && !(Plain && Plain->Contains(Is)))
		{
			Is = Is->GetAttachParentActor();
		}
		return Is;
	}

	bool HasBody(const AActor* Is)
	{
		if (Is->FindComponentByClass<UPurrBodyComponent>() || Is->FindComponentByClass<UPurrCharacterMovement>())
		{
			return true;
		}
		TInlineComponentArray<UPrimitiveComponent*> Components(Is);
		return Components.ContainsByPredicate([](const UPrimitiveComponent* One) { return One->GetCollisionEnabled() != ECollisionEnabled::NoCollision; });
	}

	void LeaveOut(const UPhysicsConstraintComponent* One, const FString& Why)
	{
		UE_LOG(LogPurr, Warning, TEXT("The match leaves out %s of %s: %s."), *One->GetName(), *One->GetOwner()->GetActorNameOrLabel(), *Why);
	}

	// Its two, b first as Unreal measures its first Actor from its second, and Box3D its b from its a. False where there's
	// nothing the match can hold, and why, unless both are the world
	bool Ends(const UPhysicsConstraintComponent* One, const AActor* (&Out)[2], FString& Why)
	{
		Out[0] = End(One, 1);
		Out[1] = End(One, 0);
		if (!Out[0] && !Out[1])
		{
			return false; // Unreal's own, or simulated code's to give
		}
		if (Out[0] == Out[1])
		{
			Why = TEXT("both of its ends are parts of one Actor, which is one body in the match. Make each part an Actor of its own, and join those");
			return false;
		}
		if (const AActor* const* Bare = Algo::FindByPredicate(Out, [](const AActor* Is) { return Is && !HasBody(Is); }))
		{
			Why = FString::Printf(TEXT("%s has no body to hold. Give it a Purr Body and collision"), *(*Bare)->GetActorNameOrLabel());
			return false;
		}
		return true;
	}

	// How hard one of its motors pulls, as Unreal's own simulation has it: the spring where its position drive is on, the
	// damper where its velocity drive is, each by the engine's scale, and a Max Force of 0 is none
	FString Pull(const FConstraintDrive& Is, double Spring, double Damper, const TCHAR* Names[3])
	{
		TArray<FString> Out;
		const double Values[] = { Is.bEnablePositionDrive ? Is.Stiffness * Spring : 0, Is.bEnableVelocityDrive ? Is.Damping * Damper : 0, Is.MaxForce };
		for (int32 k = 0; k < 3; k++)
		{
			if (Values[k] > 0)
			{
				Out.Add(FString::Printf(TEXT("%s = %s"), Names[k], *Number(FMath::Min(Values[k], 1e12)))); // The most a joint takes
			}
		}
		return Is.bEnablePositionDrive || Is.bEnableVelocityDrive ? FString::Join(Out, TEXT(", ")) : FString();
	}

	const TCHAR* Pulls[] = { TEXT("stiffness"), TEXT("damping"), TEXT("maxForce") }, *Twisted[] = { TEXT("twistStiffness"), TEXT("twistDamping"), TEXT("twistMaxForce") };

	// The motors of a joint that turns about `About`, or about every axis where that's none (its twist only where bTwists):
	// `Target` is what its joint has of them, and the rest is a Box3D.JointDrive. Nothing where Unreal's do nothing either.
	FString Turned(const FAngularDriveConstraint& Is, int32 About, bool bTwists, const FQuat& Frame, FString& Target)
	{
		const bool bSlerp = Is.AngularDriveMode == EAngularDriveMode::SLERP;
		if (bSlerp && (About != INDEX_NONE || !bTwists))
		{
			return FString(); // It takes every angular axis free, and Unreal leaves it off otherwise
		}
		const double Spring = Chaos::ConstraintSettings::AngularDriveStiffnessScale(), Damper = Chaos::ConstraintSettings::AngularDriveDampingScale();
		const FQuat To = Frame.Inverse() * Is.OrientationTarget.Quaternion() * Frame; // Of our axes: its z is what turns
		const FVector Speed = Frame.UnrotateVector(Is.AngularVelocityTarget * (2 * UE_DOUBLE_PI));
		const FConstraintDrive& Bends = bSlerp ? Is.SlerpDrive : Is.SwingDrive, &Twists = bSlerp ? Is.SlerpDrive : Is.TwistDrive;
		TArray<FString> Out;
		auto Add = [&Out](const FString& One)
		{
			if (!One.IsEmpty())
			{
				Out.Add(One);
			}
		};
		if (About != INDEX_NONE)
		{
			const FConstraintDrive& One = About == 0 ? Twists : Bends;
			Add(Pull(One, Spring, Damper, Pulls));
			if (Out.IsEmpty())
			{
				return FString();
			}
			Target = One.bEnablePositionDrive ? TEXT("targetAngle = ") + Number(2 * FMath::Atan2(To.Z, To.W)) : FString();
			Add(One.bEnableVelocityDrive && Speed.Z != 0 ? TEXT("speed = ") + Number(Speed.Z) : FString());
		}
		else
		{
			Add(Pull(Bends, Spring, Damper, Pulls));
			Add(bTwists ? Pull(Twists, Spring, Damper, Twisted) : FString());
			if (Out.IsEmpty())
			{
				return FString();
			}
			Target = Bends.bEnablePositionDrive || Twists.bEnablePositionDrive ? TEXT("targetRotation = ") + Turn(To) : FString();
			// Twist and Swing's speed is about what turns, and SLERP's about what it turns from
			const FVector Whirls = Bends.bEnableVelocityDrive || Twists.bEnableVelocityDrive ? (bSlerp ? Speed : FVector(Speed.X, Speed.Y, 0)) : FVector::ZeroVector;
			Add(Whirls.IsZero() ? FString() : TEXT("velocity = ") + Vector(Whirls));
			Add(!bSlerp && Twists.bEnableVelocityDrive && Speed.Z != 0 ? TEXT("speed = ") + Number(Speed.Z) : FString());
		}
		Add(Is.bAccelerationMode ? TEXT("acceleration = true") : TEXT(""));
		return TEXT(", Box3D.JointDrive { ") + FString::Join(Out, TEXT(", ")) + TEXT(" }");
	}

	FString Slid(const FLinearDriveConstraint& Is, int32 Along, FString& Target)
	{
		const FConstraintDrive& One = Along == 0 ? Is.XDrive : Along == 1 ? Is.YDrive : Is.ZDrive;
		FString Out = Pull(One, Chaos::ConstraintSettings::LinearDriveStiffnessScale(), Chaos::ConstraintSettings::LinearDriveDampingScale(), Pulls);
		if (Out.IsEmpty())
		{
			return Out;
		}
		Target = One.bEnablePositionDrive ? TEXT("targetTranslation = ") + Number(Is.PositionTarget[Along]) : FString();
		Out += One.bEnableVelocityDrive && Is.VelocityTarget[Along] != 0 ? TEXT(", speed = ") + Number(Is.VelocityTarget[Along]) : TEXT("");
		return TEXT(", Box3D.JointDrive { ") + Out + (Is.bAccelerationMode ? TEXT(", acceleration = true }") : TEXT(" }"));
	}

	bool HasMotors(const FConstraintInstance& Is)
	{
		return Is.IsLinearPositionDriveEnabled() || Is.IsLinearVelocityDriveEnabled() || Is.IsAngularOrientationDriveEnabled() || Is.IsAngularVelocityDriveEnabled();
	}

	// How it lets its Actors move along one of its axes. A soft limit with no spring and no damper, which ticking its Soft
	// Constraint alone leaves, holds nothing in Unreal
	ELinearConstraintMotion Along(const FConstraintInstance& Is, int32 Axis)
	{
		const FLinearConstraint& Of = Is.ProfileInstance.LinearLimit;
		const ELinearConstraintMotion Motion = Axis == 0 ? Of.XMotion : Axis == 1 ? Of.YMotion : Of.ZMotion;
		return Motion == LCM_Limited && Of.Limit > 0 && Of.bSoftConstraint && Of.Stiffness <= 0 && Of.Damping <= 0 ? LCM_Free : Motion;
	}

	// One of its limits gives way as a spring would. An angular limit is soft by default, at a stiffness nothing gives way by.
	bool HasSoftLimit(const FConstraintInstance& Is)
	{
		const FConstraintProfileProperties& Of = Is.ProfileInstance;
		const bool bSlides = Of.LinearLimit.XMotion == LCM_Limited || Of.LinearLimit.YMotion == LCM_Limited || Of.LinearLimit.ZMotion == LCM_Limited;
		const auto Gives = [](const FConstraintBaseParams& One) { return One.bSoftConstraint && One.Stiffness * Chaos::ConstraintSettings::SoftAngularStiffnessScale() < 1e4; };
		return (bSlides && Of.LinearLimit.bSoftConstraint && (Of.LinearLimit.Stiffness > 0 || Of.LinearLimit.Damping > 0)) || (Of.TwistLimit.TwistMotion == ACM_Limited && Gives(Of.TwistLimit))
			|| ((Of.ConeLimit.Swing1Motion == ACM_Limited || Of.ConeLimit.Swing2Motion == ACM_Limited) && Gives(Of.ConeLimit));
	}

	// What its Linear Limit grows by: how large its component is, while Scale Linear Limits is on
	double Grown(const UPhysicsConstraintComponent* One)
	{
		return One->ConstraintInstance.bScaleLinearLimits ? One->GetComponentScale().GetAbsMin() : 1;
	}

	FString Made(const TCHAR* Kind, TArray<FString> With, const FString& Target)
	{
		if (!Target.IsEmpty())
		{
			With.Add(Target);
		}
		return FString::Printf(TEXT("Box3D.%sJoint { %s }"), Kind, *FString::Join(With, TEXT(", ")));
	}

	// Which of Box3D's joints it is, with its settings and its motors, and how its frames turn from the constraint's: Box3D
	// turns about their z and slides along their x, where Unreal names its axes. `Why`: what to change, where it's none
	FString Kind(const UPhysicsConstraintComponent* One, FQuat& Frame, FString& Why)
	{
		const FConstraintInstance& Is = One->ConstraintInstance;
		const FVector Axes[] = { FVector::ForwardVector, FVector::RightVector, FVector::UpVector };
		const double Reach = Is.GetLinearLimit() * Grown(One);
		const ELinearConstraintMotion Moves[] = { ::Along(Is, 0), ::Along(Is, 1), ::Along(Is, 2) };
		// Twist is about x, Swing 2 about y and Swing 1 about z
		const EAngularConstraintMotion Turns[] = { Is.GetAngularTwistMotion(), Is.GetAngularSwing2Motion(), Is.GetAngularSwing1Motion() };
		const float Limits[] = { Is.GetAngularTwistLimit(), Is.GetAngularSwing2Limit(), Is.GetAngularSwing1Limit() };
		int32 Moving = 0, Turning = 0, Along = 0, About = 0, Loose = 0;
		for (int32 Axis = 0; Axis < 3; Axis++)
		{
			if (Moves[Axis] != LCM_Locked && !(Moves[Axis] == LCM_Limited && Reach <= 0))
			{
				Moving++;
				Along = Axis;
				Loose += Moves[Axis] == LCM_Free;
			}
			if (Turns[Axis] != ACM_Locked)
			{
				Turning++;
				About = Axis;
			}
		}
		if (Loose == 3 && Turns[0] == ACM_Free && Turns[1] == ACM_Free && Turns[2] == ACM_Free)
		{
			if (HasMotors(Is))
			{
				Why = TEXT("everything about it is free, and the match has motors only on what is held otherwise. Lock all of its Linear Limits, or all but one and every Angular Limit");
				return FString();
			}
			return TEXT("Box3D.FilterJoint { }"); // It holds nothing: what it may say is that the two don't collide
		}
		if (Moving == 1 && Turning == 0)
		{
			Frame = FQuat::FindBetweenNormals(FVector::ForwardVector, Axes[Along]);
			TArray<FString> With;
			if (Moves[Along] != LCM_Free)
			{
				With.Add(FString::Printf(TEXT("enableLimit = true, lowerTranslation = %s, upperTranslation = %s"), *Number(-Reach), *Number(Reach)));
			}
			FString Target;
			const FString Motors = Slid(Is.ProfileInstance.LinearDrive, Along, Target);
			return Made(TEXT("Prismatic"), With, Target) + Motors;
		}
		if (Moving)
		{
			Why = TEXT("it lets its Actors move along more than one axis, or move and turn. Lock all of its Linear Limits, or all but one and every Angular Limit");
			return FString();
		}
		if (Turning == 0)
		{
			return TEXT("Box3D.WeldJoint { }");
		}
		if (Turning == 1)
		{
			Frame = FQuat::FindBetweenNormals(FVector::UpVector, Axes[About]);
			const double Most = FMath::DegreesToRadians(double(Limits[About]));
			TArray<FString> With;
			if (Turns[About] != ACM_Free)
			{
				With.Add(FString::Printf(TEXT("enableLimit = true, lowerAngle = %s, upperAngle = %s"), *Number(-Most), *Number(Most)));
			}
			FString Target;
			const FString Motors = Turned(Is.ProfileInstance.AngularDrive, About, true, Frame, Target);
			return Made(TEXT("Revolute"), With, Target) + Motors;
		}
		if (Turns[1] != Turns[2] || (Turns[1] == ACM_Limited && !FMath::IsNearlyEqual(Limits[1], Limits[2])))
		{
			Why = TEXT("its two swings differ. Give Swing 1 and Swing 2 the same motion and the same limit, or lock all of its Angular Limits but one");
			return FString();
		}
		Frame = FQuat::FindBetweenNormals(FVector::UpVector, FVector::ForwardVector);
		TArray<FString> With;
		if (Turns[1] == ACM_Limited)
		{
			With.Add(TEXT("enableConeLimit = true, coneAngle = ") + Number(FMath::DegreesToRadians(double(Limits[1]))));
		}
		if (Turns[0] != ACM_Free)
		{
			const double Most = Turns[0] == ACM_Locked ? 0 : FMath::DegreesToRadians(double(Limits[0]));
			With.Add(FString::Printf(TEXT("enableTwistLimit = true, lowerTwistAngle = %s, upperTwistAngle = %s"), *Number(-Most), *Number(Most)));
		}
		FString Target;
		const FString Motors = Turned(Is.ProfileInstance.AngularDrive, INDEX_NONE, Turns[0] != ACM_Locked, Frame, Target);
		return Made(TEXT("Spherical"), With, Target) + Motors;
	}
}

namespace
{
	const TCHAR* const Soft = TEXT("a limit with Soft Constraint on, which the match holds as a hard one. Turn it off, and pull what it holds back with a Position Drive");

	// Why its angular motors turn nothing where one of them is on, as Unreal's don't either: by the numbers that UnrealIdle has
	// of it (constraints.inc), so what was said here isn't said again as it plays
	int32 Idle(const UPhysicsConstraintComponent* One, FString& Has)
	{
		const FConstraintInstance& Is = One->ConstraintInstance;
		const FAngularDriveConstraint& Of = Is.ProfileInstance.AngularDrive;
		const auto IsOn = [](const FConstraintDrive& Drive) { return (Drive.bEnablePositionDrive && Drive.Stiffness > 0) || (Drive.bEnableVelocityDrive && Drive.Damping > 0); };
		const auto Held = [&Is](int32 Axis) { const ELinearConstraintMotion Motion = Along(Is, Axis); return Motion == LCM_Locked || (Motion == LCM_Limited && Is.GetLinearLimit() <= 0); };
		const bool bTwists = Is.GetAngularTwistMotion() != ACM_Locked, b2 = Is.GetAngularSwing2Motion() != ACM_Locked, b1 = Is.GetAngularSwing1Motion() != ACM_Locked;
		const bool bOwn = IsOn(Of.TwistDrive) || IsOn(Of.SwingDrive), bSlerp = IsOn(Of.SlerpDrive);
		const bool bTurned = Of.AngularDriveMode == EAngularDriveMode::SLERP ? bSlerp && bTwists && b1 && b2 : (bTwists && IsOn(Of.TwistDrive)) || ((b1 || b2) && IsOn(Of.SwingDrive));
		if (!(bTwists || b1 || b2) || !Held(0) || !Held(1) || !Held(2) || !(bOwn || bSlerp) || bTurned)
		{
			return 0;
		}
		const int32 Why = Of.AngularDriveMode == EAngularDriveMode::SLERP ? (bSlerp ? 8 : 6) : bOwn ? 9 : 7;
		const TCHAR* const What = Why == 6 ? TEXT("it's one of Twist and Swing, and its Angular Drive Mode is SLERP. Choose Twist and Swing there")
			: Why == 7 ? TEXT("it's a SLERP one, and its Angular Drive Mode is Twist and Swing. Choose SLERP there")
			: Why == 8 ? TEXT("a SLERP motor turns only what no Angular Limit locks. Unlock all three, or choose Twist and Swing as its Angular Drive Mode and turn that mode's drives on")
			: TEXT("it turns about an axis that is locked. Twist's is about X, and Swing's about Y (Swing 2) and Z (Swing 1)");
		Has = FString(TEXT("a motor that turns nothing: ")) + What;
		return Why;
	}

	// What of a joint does nothing in the match, or something else than in Unreal. What Idle gives of it
	int32 Say(const UPhysicsConstraintComponent* One)
	{
		FString Has;
		const int32 Why = Idle(One, Has);
		for (const FString& What : { HasSoftLimit(One->ConstraintInstance) ? FString(Soft) : FString(), Has })
		{
			if (!What.IsEmpty())
			{
				UE_LOG(LogPurr, Warning, TEXT("%s of %s has %s."), *One->GetName(), *One->GetOwner()->GetActorNameOrLabel(), *What);
			}
		}
		return Why;
	}

	FString Motor(const TCHAR* Name, const FConstraintDrive& Is)
	{
		return FString::Printf(TEXT(", %s = UnrealMotor { Position = %s, Velocity = %s, Stiffness = %s, Damping = %s, MaxForce = %s }"), Name, Said(Is.bEnablePositionDrive), Said(Is.bEnableVelocityDrive),
			*Number(Is.Stiffness), *Number(Is.Damping), *Number(Is.MaxForce));
	}

	TArray<const UPhysicsConstraintComponent*> Sorted(const AActor* Actor)
	{
		TInlineComponentArray<UPhysicsConstraintComponent*> Its(Actor);
		TArray<const UPhysicsConstraintComponent*> Out(Its);
		Out.Sort([](const UPhysicsConstraintComponent& A, const UPhysicsConstraintComponent& B) { return A.GetFName().LexicalLess(B.GetFName()); });
		return Out;
	}
}

const TCHAR* const PurrJoints::Asks = TEXT("Spawn(UnrealHolds {");
const TCHAR* const PurrJoints::Heard = TEXT("// What the level has a constraint of an Actor's hold, which its class can't say\n"
	"component UnrealHolds { Entity Of; long Which; Entity First; Entity Second; }\n"
	"event(EarlySpawned) UnrealHoldPlaced(UnrealHolds asks, mut World world)\n"
	"{\n"
	"    for (var e = world.FirstChild(asks.Of); e != default; e = world.NextSibling(e))\n"
	"        if (world.TryGet<UPhysicsConstraintComponent>(e, out var its) && its.Which == asks.Which) UnrealHold(world, e, UnrealStands { }, asks.First, asks.Second);\n"
	"    this.Destroy();\n"
	"}\n");

bool PurrJoints::Takes(const UPhysicsConstraintComponent* Joint, TArray<FString>& Notes)
{
	const AActor* Two[2];
	FQuat Frame;
	FString Why;
	if (!Ends(Joint, Two, Why) || Kind(Joint, Frame, Why).IsEmpty())
	{
		if (!Why.IsEmpty())
		{
			Notes.Add(Why);
		}
		return false;
	}
	FString Has;
	Idle(Joint, Has);
	for (const FString& What : { HasSoftLimit(Joint->ConstraintInstance) ? FString(Soft) : FString(), Has })
	{
		if (!What.IsEmpty())
		{
			Notes.Add(TEXT("it has ") + What);
		}
	}
	return true;
}

bool PurrJoints::Holds(const AActor& Actor)
{
	return Sorted(&Actor).ContainsByPredicate([](const UPhysicsConstraintComponent* One) { return End(One, 0) || End(One, 1); });
}

void PurrJoints::Hold(const AActor* Actor, bool bSample, TArray<FPurrBodies::FChild>& Out, TArray<FPurrIgnored::FOne>& Ignored)
{
	const TArray<const UPhysicsConstraintComponent*> Its = Sorted(Actor);
	for (int32 i = 0; i < Its.Num(); i++)
	{
		const UPhysicsConstraintComponent* One = Its[i];
		const FConstraintInstance& Is = One->ConstraintInstance;
		const FConstraintProfileProperties& Of = Is.ProfileInstance;
		const FTransform On = Actor->GetActorTransform();
		const int32 Wrong = Say(One);
		const AActor* Two[2];
		FString Why;
		const bool bHolds = Ends(One, Two, Why);
		if (!Why.IsEmpty())
		{
			LeaveOut(One, Why);
		}
		else
		{
			FPurrIgnored::OfConstraint(*One, bSample, Ignored);
		}
		FString Made = FString::Printf(TEXT("Which = %llu, Offset = %s, Turn = %s, Moves = int3(%d, %d, %d), Reach = %s, Turns = int3(%d, %d, %d), Angles = float3(%s, %s, %s)"), Purr::ComponentKey(*One),
			*Vector(On.InverseTransformPosition(One->GetComponentLocation())), *Turn(On.GetRotation().Inverse() * One->GetComponentQuat()), int32(Along(Is, 0)), int32(Along(Is, 1)),
			int32(Along(Is, 2)), *Number(Is.GetLinearLimit()), int32(Is.GetAngularTwistMotion()), int32(Is.GetAngularSwing2Motion()), int32(Is.GetAngularSwing1Motion()),
			*Number(Is.GetAngularTwistLimit()), *Number(Is.GetAngularSwing2Limit()), *Number(Is.GetAngularSwing1Limit()));
		Made += Motor(TEXT("AlongX"), Of.LinearDrive.XDrive) + Motor(TEXT("AlongY"), Of.LinearDrive.YDrive) + Motor(TEXT("AlongZ"), Of.LinearDrive.ZDrive);
		Made += Motor(TEXT("Twist"), Of.AngularDrive.TwistDrive) + Motor(TEXT("Swing"), Of.AngularDrive.SwingDrive) + Motor(TEXT("Slerp"), Of.AngularDrive.SlerpDrive);
		Made += FString::Printf(TEXT(", PositionTarget = %s, VelocityTarget = %s, OrientationTarget = %s, AngularVelocityTarget = %s, Scales = float4(%s, %s, %s, %s), AcceleratesAlong = %s, AcceleratesAbout = %s, Slerps = %s, Collides = %s"),
			*Vector(Of.LinearDrive.PositionTarget), *Vector(Of.LinearDrive.VelocityTarget), *Turn(Of.AngularDrive.OrientationTarget.Quaternion()), *Vector(Of.AngularDrive.AngularVelocityTarget),
			*Number(Chaos::ConstraintSettings::LinearDriveStiffnessScale()), *Number(Chaos::ConstraintSettings::LinearDriveDampingScale()), *Number(Chaos::ConstraintSettings::AngularDriveStiffnessScale()),
			*Number(Chaos::ConstraintSettings::AngularDriveDampingScale()), Said(Of.LinearDrive.bAccelerationMode), Said(Of.AngularDrive.bAccelerationMode), Said(Of.AngularDrive.AngularDriveMode == EAngularDriveMode::SLERP),
			Said(!Is.IsCollisionDisabled()));
		Made += (Is.IsLinearBreakable() ? TEXT(", BreakForce = ") + Number(Is.GetLinearBreakThreshold()) : FString()) + (Is.IsAngularBreakable() ? TEXT(", BreakTorque = ") + Number(Is.GetAngularBreakThreshold()) : FString());
		Made += Wrong ? FString::Printf(TEXT(", Wrong = %d"), Wrong) : FString();
		Made += Is.AngularRotationOffset.IsZero() ? FString() : TEXT(", Tilt = ") + Turn(Is.AngularRotationOffset.Quaternion());
		const FVector Size = Is.bScaleLinearLimits ? One->GetComponentScale() / Actor->GetActorScale3D().GetAbs().ComponentMax(FVector(UE_SMALL_NUMBER)) : FVector::ZeroVector;
		Made += Size.Equals(FVector::OneVector, 1e-6) ? FString() : TEXT(", Grows = ") + Vector(Size);
		if (bHolds && (!Two[0] || Two[0] == Actor) && (!Two[1] || Two[1] == Actor))
		{
			Made += Two[1] ? TEXT(", First = this.root, Holds = true") : TEXT(", Second = this.root, Holds = true");
		}
		FPurrBodies::FChild& Child = Out.AddDefaulted_GetRef();
		Child.Is = One;
		Child.Name = FString::Printf(TEXT("PurrConstraint%d"), i);
		Child.Text = FString::Printf(TEXT("entity %s { Box3D.Body { type = Box3D.BodyType.Static }; UPhysicsConstraintComponent { %s }; }"), *Child.Name, *Made); // Its body is the world, for an end that is none
	}
}

FString PurrJoints::Write(UWorld* Level, const TMap<const AActor*, FString>& Names, TSet<const AActor*>& Named, bool bCoded, const TSet<const AActor*>& Own, TArray<FPurrIgnored::FOne>& Ignored)
{
	const TGuardValue<const TSet<const AActor*>*> Known(Plain, &Own);
	TArray<const UPhysicsConstraintComponent*> All;
	for (TActorIterator<AActor> Actor(Level); Actor; ++Actor)
	{
		TInlineComponentArray<UPhysicsConstraintComponent*> Components(*Actor);
		All.Append(Components);
	}
	// The same level is the same text
	All.Sort([](const UPhysicsConstraintComponent& A, const UPhysicsConstraintComponent& B) { return A.GetPathName() < B.GetPathName(); });
	FString Out;
	for (const UPhysicsConstraintComponent* One : All)
	{
		const FConstraintInstance& Is = One->ConstraintInstance;
		// Unreal measures its first Actor from its second, and Box3D its b from its a
		const AActor* const Its = One->GetOwner();
		if (bCoded && Its->IsA<ASimulatedActor>()) // Hold has said what is wrong with it
		{
			const AActor* const By[] = { End(One, 0), End(One, 1) };
			const auto Has = [&Names](const AActor* End) { return !End || Names.Contains(End); };
			if (Names.Contains(Its) && Has(By[0]) && Has(By[1]) && By[0] != By[1] && ((By[0] && By[0] != Its) || (By[1] && By[1] != Its)) && !Algo::FindByPredicate(By, [](const AActor* End) { return End && !HasBody(End); }))
			{
				Out += FString::Printf(TEXT("    %s Of = %s, Which = %llu%s%s });\n"), Asks, *Names[Its], Purr::ComponentKey(*One), By[0] ? *(TEXT(", First = ") + Names[By[0]]) : TEXT(""),
					By[1] ? *(TEXT(", Second = ") + Names[By[1]]) : TEXT(""));
				Named.Append({ Its, By[0], By[1] });
			}
			continue;
		}
		const AActor* Ends[2];
		FQuat Frame = FQuat::Identity;
		FString Why;
		const FString Joint = ::Ends(One, Ends, Why) ? Kind(One, Frame, Why) : FString();
		if (Joint.IsEmpty())
		{
			if (!Why.IsEmpty())
			{
				LeaveOut(One, Why);
			}
			continue;
		}
		Say(One);
		FPurrIgnored::OfConstraint(*One, false, Ignored);
		FVector At = One->GetComponentLocation();
		if (Is.GetAngularTwistMotion() == ACM_Locked && Is.GetAngularSwing1Motion() == ACM_Locked && Is.GetAngularSwing2Motion() == ACM_Locked && !Is.IsAngularBreakable())
		{
			// What can't turn is held the same from anywhere, and stiffest from where it is: not at the end of a long arm. Of two,
			// from where the one is that physics moves
			const bool bFrom[2] = { Ends[0] && (!Ends[1] || FPurrBodies::Simulates(Ends[0])), Ends[1] && (!Ends[0] || FPurrBodies::Simulates(Ends[1])) };
			At = bFrom[0] == bFrom[1] ? (Ends[0]->GetActorLocation() + Ends[1]->GetActorLocation()) / 2 : Ends[bFrom[1]]->GetActorLocation();
		}
		// Its Angular Rotation Offset turns its second Actor's frame (UpdateConstraintFrames), and with that what is at At there
		const FQuat Whole = One->GetComponentQuat(), Tilt = Is.AngularRotationOffset.Quaternion();
		const FVector From = One->GetComponentLocation(), Places[] = { From + Whole * (Tilt * Whole.UnrotateVector(At - From)), At };
		const FQuat Turns[] = { Whole * Tilt * Frame, Whole * Frame };
		FString Body, Frames;
		for (int32 k = 0; k < 2; k++)
		{
			FString Name = TEXT("world");
			FTransform In(FQuat::Identity, Places[k]);
			if (Ends[k])
			{
				Name = Names[Ends[k]];
				Named.Add(Ends[k]);
				In = FTransform(Ends[k]->GetActorQuat(), Ends[k]->GetActorLocation());
			}
			else
			{
				Body = FString::Printf(TEXT("        Entity world = Spawn(Box3D.Body { type = Box3D.BodyType.Static, position = %s });\n"), *Vector(Places[k]));
			}
			Frames += FString::Printf(TEXT("%s = %s, anchor%s = %s, rotation%s = %s, "), k ? TEXT("b") : TEXT("a"), *Name, Nth(k), *Vector(In.InverseTransformPosition(Places[k])), Nth(k),
				*Turn(In.GetRotation().Inverse() * Turns[k]));
		}
		FString Breaks;
		if (Is.IsLinearBreakable())
		{
			Breaks += TEXT("breakForce = ") + Number(Is.GetLinearBreakThreshold());
		}
		if (Is.IsAngularBreakable())
		{
			Breaks += (Breaks.IsEmpty() ? TEXT("") : TEXT(", ")) + FString(TEXT("breakTorque = ")) + Number(Is.GetAngularBreakThreshold());
		}
		const FString* const Goes = Names.Find(Its); // With an Actor of the match, once that is destroyed
		if (Goes)
		{
			Named.Add(Its);
		}
		Out += FString::Printf(TEXT("    {\n%s        %sSpawn(Box3D.Joint { %scollideConnected = %s }, %s%s);\n%s    }\n"), *Body, Goes ? TEXT("Entity joint = ") : TEXT(""), *Frames,
			Is.IsCollisionDisabled() ? TEXT("false") : TEXT("true"), *Joint, Breaks.IsEmpty() ? TEXT("") : *(TEXT(", Box3D.Measured { ") + Breaks + TEXT(" }")),
			Goes ? *FString::Printf(TEXT("        joint.SetParent(%s, false);\n"), **Goes) : TEXT(""));
	}
	return Out;
}
