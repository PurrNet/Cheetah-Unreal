// Where an Actor's components are, for simulated code that asks or says (compiler/unreal/scenes.inc): each that a UPROPERTY the
// code names holds is a child of its Actor's entity, with its place on the one it's attached to, which is one too, up to the
// Actor's root. A collision component is one with how it is and how big (compiler/unreal/colliders.inc).

#include "PurrBodies.h"

#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/MeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/SpringArmComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrText.h"
#include "PurrWheel.h"

using namespace PurrText;

bool FPurrBodies::IsCollider(const UClass* Class)
{
	return Class && (Class == UPrimitiveComponent::StaticClass() || Class->IsChildOf(UShapeComponent::StaticClass()) || Class->IsChildOf(UMeshComponent::StaticClass()));
}

const TCHAR* FPurrBodies::TypeOf(const UClass* Class)
{
	return !IsCollider(Class) ? TEXT("USceneComponent") : Class->IsChildOf(UBoxComponent::StaticClass()) ? TEXT("UBoxComponent") : Class->IsChildOf(USphereComponent::StaticClass()) ? TEXT("USphereComponent")
		: Class->IsChildOf(UCapsuleComponent::StaticClass()) ? TEXT("UCapsuleComponent") : TEXT("UPrimitiveComponent");
}

const UPurrWheelComponent* FPurrBodies::WheelOver(const USceneComponent* Of)
{
	for (const USceneComponent* One = Of->GetAttachParent(); One; One = One->GetAttachParent())
	{
		if (const UPurrWheelComponent* Wheel = Cast<UPurrWheelComponent>(One))
		{
			return Wheel->GetOwner() == Of->GetOwner() ? Wheel : nullptr;
		}
	}
	return nullptr;
}

void FPurrBodies::Ask(const USceneComponent* One, const UClass* As)
{
	Called.Add(One);
	if (const UPrimitiveComponent* Its = IsCollider(As) ? Cast<UPrimitiveComponent>(One) : nullptr)
	{
		Met.Add(Its);
		if (bSwitches)
		{
			Named.Add(Its);
		}
	}
}

void FPurrBodies::AskNone()
{
	Called.Reset();
	Met.Reset();
	Named.Reset();
	Carried.Reset();
	Cutting.Reset();
}

// What of it is of the Actor and stays where it is on it: a pose moves a Skeletal Mesh's bones, its suspension a wheel, and a
// constraint holds where it was made
bool FPurrBodies::Stays(const USceneComponent* One, bool bPhysics) const
{
	const auto Is = [this, bPhysics](const USceneComponent* Its)
	{
		const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(Its);
		return Its->IsA<UPurrWheelComponent>() || Its->IsA<UPhysicsConstraintComponent>() || (Skin && (Animators || (bPhysics && Skin->GetCollisionEnabled() != ECollisionEnabled::NoCollision)));
	};
	TArray<USceneComponent*> Below;
	One->GetChildrenComponents(true, Below);
	return Is(One) || Below.ContainsByPredicate([&Is, One](const USceneComponent* Its) { return Its && Its->GetOwner() == One->GetOwner() && Is(Its); });
}

void FPurrBodies::NameUnder()
{
	for (const USceneComponent* One : bShifts ? Called.Array() : TArray<const USceneComponent*>())
	{
		if (One == One->GetOwner()->GetRootComponent() || Stays(One, true))
		{
			continue; // Which code can't move
		}
		TArray<USceneComponent*> All;
		One->GetChildrenComponents(true, All);
		All.Add(const_cast<USceneComponent*>(One));
		for (const USceneComponent* Child : All)
		{
			const UPrimitiveComponent* Is = Cast<UPrimitiveComponent>(Child);
			if (Is && Is->GetOwner() == One->GetOwner() && Is->GetCollisionEnabled() != ECollisionEnabled::NoCollision && !Named.Contains(Is) && !WheelOver(Is))
			{
				Named.Add(Is);
				Carried.Add(Is);
			}
		}
	}
}

const USceneComponent* FPurrBodies::Shifted(const AActor* Actor, const USceneComponent* One) const
{
	for (; bShifts && One && One->GetOwner() == Actor && One != Actor->GetRootComponent(); One = One->GetAttachParent())
	{
		if (Called.Contains(One))
		{
			return One;
		}
	}
	return nullptr;
}

FVector FPurrBodies::ScaleOnActor(const USceneComponent* One)
{
	FVector Out = FVector::OneVector;
	for (const USceneComponent* Root = One->GetOwner()->GetRootComponent(); One && One != Root; One = One->GetAttachParent())
	{
		Out *= One->GetRelativeScale3D();
		if (One->GetAttachParent() && !One->GetAttachSocketName().IsNone())
		{
			Out *= One->GetAttachParent()->GetSocketTransform(One->GetAttachSocketName(), RTS_Component).GetScale3D();
		}
	}
	for (int32 k = 0; k < 3; k++) // What Box3D takes at least (box3d.purr, Scalable)
	{
		Out[k] = FMath::Abs(Out[k]) >= 0.001 ? Out[k] : Out[k] < 0 ? -0.001 : 0.001;
	}
	return Out;
}

// Of one the code names whose place Unreal changes by itself, where the match has it as it rests
static void SayStill(const AActor* Actor, const USceneComponent* One)
{
	const auto Say = [Actor, One](const FString& Why, const FString& Fix)
	{
		UE_LOG(LogPurr, Warning, TEXT("The match has %s's %s where it rests on its Actor, and in Unreal %s. %s"), *Actor->GetActorNameOrLabel(), *One->GetName(), *Why, *Fix);
	};
	for (const USceneComponent* Up = One; Up && Up->GetOwner() == Actor && Up != Actor->GetRootComponent(); Up = Up->GetAttachParent())
	{
		const UCameraComponent* Camera = Cast<UCameraComponent>(Up);
		const USpringArmComponent* Arm = Cast<USpringArmComponent>(Up);
		if ((Camera && Camera->bUsePawnControlRotation) || (Arm && Arm->bUsePawnControlRotation))
		{
			Say(FString::Printf(TEXT("%s turns as its player looks (Use Pawn Control Rotation)"), *Up->GetName()),
				TEXT("For which way the player looks, have simulated code read Input::GetControlRotation() instead of this one's rotation."));
			return;
		}
		if (Up->IsUsingAbsoluteLocation() || Up->IsUsingAbsoluteRotation() || Up->IsUsingAbsoluteScale())
		{
			Say(FString::Printf(TEXT("%s keeps a place of its own in the level"), *Up->GetName()), TEXT("Set its Location, Rotation and Scale to Relative in Details, the arrow beside each."));
			return;
		}
		const USceneComponent* On = Up->GetAttachParent();
		if (On && On->IsA<UPurrWheelComponent>())
		{
			Say(FString::Printf(TEXT("%s goes up and down with the wheel %s"), *Up->GetName(), *On->GetName()), TEXT("Attach it to the Actor's root, or have simulated code read where the wheel is, by its GetComponentLocation()."));
			return;
		}
		if (On && On->IsA<USpringArmComponent>())
		{
			Say(FString::Printf(TEXT("%s goes where its Spring Arm, %s, has its end"), *Up->GetName(), *On->GetName()), TEXT("Attach what the match needs the place of to the Actor's root, or to a component that nothing moves."));
			return;
		}
		if (On && On->IsA<USkinnedMeshComponent>() && !Up->GetAttachSocketName().IsNone())
		{
			Say(FString::Printf(TEXT("%s goes with %s of %s as it's animated"), *Up->GetName(), *Up->GetAttachSocketName().ToString(), *On->GetName()),
				FString::Printf(TEXT("For where that is in the match, give the Actor a Purr Animator and have simulated code ask it: Animator->GetSocketLocation(TEXT(\"%s\"))."), *Up->GetAttachSocketName().ToString()));
			return;
		}
	}
}

// `, At = float3(0, 0, 50), Turn = ..., Scale = ...`, of what isn't as it is by itself
static FString PlaceOf(const FTransform& Is)
{
	return (Is.GetLocation().IsZero() ? FString() : TEXT(", At = ") + Vector(Is.GetLocation())) + (Is.GetRotation().IsIdentity(1e-9) ? FString() : TEXT(", Turn = ") + Turn(Is.GetRotation()))
		+ (Is.GetScale3D() == FVector::OneVector ? FString() : TEXT(", Scale = ") + Vector(Is.GetScale3D()));
}

// What the match has of a component's size, and what its shapes are made with (UnrealSized)
static FString SizedBy(const UPrimitiveComponent* One, FString& Size)
{
	const UBoxComponent* Box = Cast<UBoxComponent>(One);
	const USphereComponent* Ball = Cast<USphereComponent>(One);
	const UCapsuleComponent* Pill = Cast<UCapsuleComponent>(One);
	Size = TEXT(", Size = ") + Vector(Box ? Box->GetUnscaledBoxExtent() : Ball ? FVector(Ball->GetUnscaledSphereRadius(), 0, 0) : Pill ? FVector(Pill->GetUnscaledCapsuleRadius(), 0, Pill->GetUnscaledCapsuleHalfHeight()) : FVector::ZeroVector);
	return One->IsA<USkeletalMeshComponent>() ? FString() : FString::Printf(TEXT(" UnrealSized { kind = %d, grown = %s, scale = %s };"), Box ? 1 : Ball ? 2 : Pill ? 3 : 0, *Vector(One->GetComponentScale()),
		*Vector(One->GetOwner()->GetActorScale3D()));
}

void FPurrBodies::Placed(const AActor* Actor, bool bPhysics, TArray<FChild>& Out) const
{
	const USceneComponent* Root = Actor->GetRootComponent();
	TSet<const USceneComponent*> All;
	const auto Add = [&All, Actor, Root, this](const USceneComponent* One)
	{
		All.Add(One);
		for (const USceneComponent* Up = One->GetAttachParent(); bPlaces && Up && Up != Root && Up->GetOwner() == Actor; Up = Up->GetAttachParent())
		{
			All.Add(Up);
		}
	};
	for (const USceneComponent* One : Called)
	{
		if (bPlaces) Add(One);
	}
	for (const USceneComponent* One : Cutting)
	{
		if (bPlaces) Add(One);
	}
	for (const TSet<const UPrimitiveComponent*>* Set : { &Met, &Named })
	{
		for (const UPrimitiveComponent* One : *Set) Add(One);
	}
	TArray<const USceneComponent*> Its = All.Array();
	Its.Sort([](const USceneComponent& A, const USceneComponent& B) { return A.GetFName().LexicalLess(B.GetFName()); });
	TMap<const USceneComponent*, FString> Names;
	int32 Shapes = 0, Places = 0;
	const auto HasShape = [this](const USceneComponent* One)
	{
		const UPrimitiveComponent* Is = Cast<UPrimitiveComponent>(One);
		return Is && (Met.Contains(Is) || Named.Contains(Is)) ? Is : nullptr;
	};
	for (const USceneComponent* One : Its)
	{
		Names.Add(One, HasShape(One) ? FString::Printf(TEXT("PurrShape%d"), Shapes++) : FString::Printf(TEXT("PurrPlace%d"), Places++));
	}
	TMap<TPair<const USceneComponent*, FName>, FString> Sockets; // Each that one is on, with none of its own to show
	for (const USceneComponent* One : Its)
	{
		const UPrimitiveComponent* Shape = HasShape(One);
		if (Shape && bPhysics && WheelOver(One) && Named.Contains(Shape))
		{
			UE_LOG(LogPurr, Error, TEXT("Simulated code names the collision of %s's %s, to turn it off and on or to size it, and it goes up and down with a wheel, which meets the ground by itself: the match has none of it. Attach it to the Actor's root, or have the code call SetWheelEnabled(false) on the wheel."),
				*Actor->GetActorNameOrLabel(), *One->GetName());
			if (!bPlaces) continue;
			Shape = nullptr;
		}
		FChild Child;
		Child.Is = One;
		Child.bPlace = true;
		Child.Name = Names[One];
		if (bPlaces)
		{
			const USceneComponent* On = One == Root ? nullptr : One->GetAttachParent();
			const FString* Above = On ? Names.Find(On) : nullptr;
			FString Under = Above ? *Above : FString();
			const FName Socket = On ? One->GetAttachSocketName() : NAME_None;
			if (const FTransform At = Socket.IsNone() ? FTransform::Identity : On->GetSocketTransform(Socket, RTS_Component); !At.Equals(FTransform::Identity, 1e-6))
			{
				FString& Its_ = Sockets.FindOrAdd({ On, Socket });
				if (Its_.IsEmpty())
				{
					Its_ = FString::Printf(TEXT("PurrSocket%d"), Sockets.Num() - 1);
					FChild& Of = Out.AddDefaulted_GetRef();
					Of.bPlace = true;
					Of.Name = Its_;
					Of.Text = FString::Printf(TEXT("entity %s { USceneComponent { Which = 0%s%s, Kept = 2 }; }"), *Of.Name, *(Under.IsEmpty() ? FString() : TEXT(", On = ") + Under), *PlaceOf(At));
				}
				Under = Its_;
			}
			const int32 Kept = One == Root ? 1 : Stays(One, bPhysics) ? 2 : 0;
			Child.Text = FString::Printf(TEXT("USceneComponent { Which = %llu%s%s%s };"), Purr::ComponentKey(*One), *(Under.IsEmpty() ? FString() : TEXT(", On = ") + Under), *(One == Root ? FString() : PlaceOf(One->GetRelativeTransform())),
				*(Kept ? FString::Printf(TEXT(", Kept = %d"), Kept) : FString()));
			if (Called.Contains(One))
			{
				SayStill(Actor, One);
			}
		}
		if (Shape)
		{
			const ECollisionEnabled::Type How = Shape->GetCollisionEnabled();
			FString Size;
			const FString Sized = bSizes ? SizedBy(Shape, Size) : FString();
			Child.Text += FString::Printf(TEXT("%sUPrimitiveComponent { Which = %llu, Enabled = %d%s };%s"), Child.Text.IsEmpty() ? TEXT("") : TEXT(" "), Purr::ComponentKey(*Shape), int32(CollisionEnabledHasQuery(How)) + int32(CollisionEnabledHasPhysics(How)) * 2,
				*Size, *Sized);
		}
		Child.Text = FString::Printf(TEXT("entity %s { %s }"), *Child.Name, *Child.Text);
		Out.Add(Child);
	}
}
