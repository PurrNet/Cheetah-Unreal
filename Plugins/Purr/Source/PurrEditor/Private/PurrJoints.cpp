#include "PurrJoints.h"

#include "Algo/Find.h"
#include "Components/PrimitiveComponent.h"
#include "EngineUtils.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrModule.h"
#include "Simulated.h"

namespace
{
	FString Number(double Value)
	{
		return FMath::IsFinite(Value) ? FString::Printf(TEXT("%.9g"), Value) : FString(TEXT("0"));
	}

	FString Vector(const FVector& V)
	{
		return FString::Printf(TEXT("float3(%s, %s, %s)"), *Number(V.X), *Number(V.Y), *Number(V.Z));
	}

	FString Turn(const FQuat& Q)
	{
		return FString::Printf(TEXT("quaternion(%s, %s, %s, %s)"), *Number(Q.X), *Number(Q.Y), *Number(Q.Z), *Number(Q.W));
	}

	const TCHAR* Nth(int32 k)
	{
		return k ? TEXT("B") : TEXT("A");
	}

	// The simulated Actor one end is of, or null for the world: what an Actor is attached to moves it
	const AActor* End(const UPhysicsConstraintComponent* Of, const AActor* Named, FName Part)
	{
		const AActor* Is = Named ? Named : Part.IsNone() ? nullptr : Of->GetOwner();
		while (Is && !Is->IsA<ASimulatedActor>())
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

	// Which of Box3D's joints it is, with its settings, and how its frames turn from the constraint's: Box3D turns about
	// their z and slides along their x, where Unreal names its axes. `Why`: what to change, where it's none
	FString Kind(const FConstraintInstance& Is, FQuat& Frame, FString& Why)
	{
		const FVector Axes[] = { FVector::ForwardVector, FVector::RightVector, FVector::UpVector };
		const float Reach = Is.GetLinearLimit();
		const ELinearConstraintMotion Moves[] = { Is.GetLinearXMotion(), Is.GetLinearYMotion(), Is.GetLinearZMotion() };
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
			return TEXT("Box3D.FilterJoint { }"); // It holds nothing: what it may say is that the two don't collide
		}
		if (Moving == 1 && Turning == 0)
		{
			Frame = FQuat::FindBetweenNormals(FVector::ForwardVector, Axes[Along]);
			return Moves[Along] == LCM_Free ? FString(TEXT("Box3D.PrismaticJoint { }"))
				: FString::Printf(TEXT("Box3D.PrismaticJoint { enableLimit = true, lowerTranslation = %s, upperTranslation = %s }"), *Number(-Reach), *Number(Reach));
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
			return Turns[About] == ACM_Free ? FString(TEXT("Box3D.RevoluteJoint { }"))
				: FString::Printf(TEXT("Box3D.RevoluteJoint { enableLimit = true, lowerAngle = %s, upperAngle = %s }"), *Number(-Most), *Number(Most));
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
		return TEXT("Box3D.SphericalJoint { ") + FString::Join(With, TEXT(", ")) + TEXT(" }");
	}
}

FString PurrJoints::Write(UWorld* Level, const TMap<const AActor*, FString>& Names, TSet<const AActor*>& Named)
{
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
		const AActor* Ends[] = { End(One, One->ConstraintActor1, One->ComponentName1.ComponentName), End(One, One->ConstraintActor2, One->ComponentName2.ComponentName) };
		if (!Ends[0] && !Ends[1])
		{
			continue; // Unreal's own
		}
		auto LeaveOut = [One](const FString& Why)
		{
			UE_LOG(LogPurr, Warning, TEXT("The match leaves out %s of %s: %s."), *One->GetName(), *One->GetOwner()->GetActorNameOrLabel(), *Why);
		};
		if (Ends[0] == Ends[1])
		{
			LeaveOut(TEXT("both of its ends are parts of one Actor, which is one body in the match. Make each part an Actor of its own, and join those"));
			continue;
		}
		const AActor* const* Bare = Algo::FindByPredicate(Ends, [](const AActor* End) { return End && !HasBody(End); });
		if (Bare)
		{
			LeaveOut(FString::Printf(TEXT("%s has no body to hold. Give it a Purr Body and collision"), *(*Bare)->GetActorNameOrLabel()));
			continue;
		}
		FQuat Frame = FQuat::Identity;
		FString Why;
		const FString Joint = Kind(Is, Frame, Why);
		if (Joint.IsEmpty())
		{
			LeaveOut(Why);
			continue;
		}
		if (Is.IsLinearPositionDriveEnabled() || Is.IsLinearVelocityDriveEnabled() || Is.IsAngularOrientationDriveEnabled() || Is.IsAngularVelocityDriveEnabled())
		{
			UE_LOG(LogPurr, Warning, TEXT("%s of %s holds in the match, and its motors do nothing there yet. Push what it holds with its Purr Body's AddForce or AddTorque."), *One->GetName(), *One->GetOwner()->GetActorNameOrLabel());
		}
		FVector At = One->GetComponentLocation();
		if (Is.GetAngularTwistMotion() == ACM_Locked && Is.GetAngularSwing1Motion() == ACM_Locked && Is.GetAngularSwing2Motion() == ACM_Locked && !Is.IsAngularBreakable())
		{
			// What can't turn is held the same from anywhere, and stiffest from where it is: not at the end of a long arm
			At = Ends[0] && Ends[1] ? (Ends[0]->GetActorLocation() + Ends[1]->GetActorLocation()) / 2 : (Ends[0] ? Ends[0] : Ends[1])->GetActorLocation();
		}
		const FQuat Whole = One->GetComponentQuat() * Frame;
		FString Body, Frames;
		for (int32 k = 0; k < 2; k++)
		{
			FString Name = TEXT("world");
			FTransform In(FQuat::Identity, At);
			if (Ends[k])
			{
				Name = Names[Ends[k]];
				Named.Add(Ends[k]);
				In = FTransform(Ends[k]->GetActorQuat(), Ends[k]->GetActorLocation());
			}
			else
			{
				Body = FString::Printf(TEXT("        Entity world = Spawn(Box3D.Body { type = Box3D.BodyType.Static, position = %s });\n"), *Vector(At));
			}
			Frames += FString::Printf(TEXT("%s = %s, anchor%s = %s, rotation%s = %s, "), k ? TEXT("b") : TEXT("a"), *Name, Nth(k), *Vector(In.InverseTransformPosition(At)), Nth(k),
				*Turn(In.GetRotation().Inverse() * Whole));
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
		Out += FString::Printf(TEXT("    {\n%s        Spawn(Box3D.Joint { %scollideConnected = %s }, %s%s);\n    }\n"), *Body, *Frames, Is.IsCollisionDisabled() ? TEXT("false") : TEXT("true"), *Joint,
			Breaks.IsEmpty() ? TEXT("") : *(TEXT(", Box3D.Measured { ") + Breaks + TEXT(" }")));
	}
	return Out;
}
