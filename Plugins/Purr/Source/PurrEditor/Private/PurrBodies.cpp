#include "PurrBodies.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PreviewScene.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrModule.h"
#include "PurrNames.h"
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

	const TCHAR* Said(bool bIs)
	{
		return bIs ? TEXT("true") : TEXT("false");
	}

	// The channels that are what an object is, and not what a trace asks for
	constexpr int64 Objects = 1 << ECC_WorldStatic | 1 << ECC_WorldDynamic | 1 << ECC_Pawn | 1 << ECC_PhysicsBody | 1 << ECC_Vehicle | 1 << ECC_Destructible;

	int64 Answers(const UPrimitiveComponent* Of, ECollisionResponse Least)
	{
		int64 Mask = 0;
		for (int32 Channel = 0; Channel < 32; Channel++)
		{
			Mask |= Of->GetCollisionResponseToChannel(ECollisionChannel(Channel)) >= Least ? int64(1) << Channel : 0;
		}
		return Mask;
	}
}

FPurrBodies::FPurrBodies() = default;
FPurrBodies::~FPurrBodies() = default;

bool FPurrBodies::Any(UWorld* Level)
{
	for (TActorIterator<ASimulatedActor> Actor(Level); Actor; ++Actor)
	{
		if (Actor->FindComponentByClass<UPurrBodyComponent>())
		{
			return true;
		}
	}
	return false;
}

// `At`: where its geometry is. `In`: where the body is, with no scale
void FPurrBodies::Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out) const
{
	const ECollisionEnabled::Type Enabled = From->GetCollisionEnabled();
	UBodySetup* Setup = Enabled == ECollisionEnabled::NoCollision ? nullptr : const_cast<UPrimitiveComponent*>(From)->GetBodySetup();
	const int64 Blocks = Answers(From, ECR_Block), Sees = Answers(From, ECR_Overlap);
	const bool bSensor = !(Blocks & Objects);
	if (!Setup || (bSensor && !(Sees & Objects)))
	{
		return;
	}
	FShape Shape;
	Shape.Category = int64(1) << From->GetCollisionObjectType();
	Shape.Mask = bSensor ? Sees : Enabled == ECollisionEnabled::QueryOnly ? Blocks & ~Objects : Blocks;
	const UPhysicalMaterial* Is = FBodyInstance::GetSimplePhysicalMaterial(&From->BodyInstance, const_cast<UPrimitiveComponent*>(From), Setup);
	// Unreal's density is in grams a cubic centimeter, and the match's units are centimeters and kilograms
	const FString Made = FString::Printf(TEXT(", density = %s, friction = %s, bounce = %s, sensor = %s"), *Number((Is ? Is->Density : 1) * 0.001), *Number(Is ? Is->Friction : 0.7),
		*Number(Is ? Is->Restitution : 0.3), Said(bSensor));
	const FTransform Whole = FTransform(At.GetRotation(), At.GetLocation()).GetRelativeTransform(In);
	const FVector Scale = At.GetScale3D();
	auto Add = [&](const TCHAR* Kind, const FString& Fields, const FVector& Center, const FQuat& Rotation, bool bTurns)
	{
		Shape.Kind = Kind;
		Shape.Fields = Fields + TEXT(", offset = ") + Vector(Whole.TransformPosition(Center)) + (bTurns ? TEXT(", rotation = ") + Turn(Whole.GetRotation() * Rotation) : FString()) + Made;
		Out.Add(Shape);
	};
	const FKAggregateGeom& All = Setup->AggGeom;
	for (const FKBoxElem& One : All.BoxElems)
	{
		const FKBoxElem Box = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Box"), TEXT("size = ") + Vector(FVector(Box.X, Box.Y, Box.Z)), Box.Center, Box.Rotation.Quaternion(), true);
	}
	for (const FKSphereElem& One : All.SphereElems)
	{
		const FKSphereElem Ball = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Sphere"), TEXT("radius = ") + Number(Ball.Radius), Ball.Center, FQuat::Identity, false);
	}
	for (const FKSphylElem& One : All.SphylElems)
	{
		// Box3D's stands along its y
		const FKSphylElem Pill = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Capsule"), FString::Printf(TEXT("radius = %s, height = %s"), *Number(Pill.Radius), *Number(Pill.Length + 2 * Pill.Radius)), Pill.Center,
			Pill.Rotation.Quaternion() * FQuat(FVector(1, 0, 0), UE_HALF_PI), true);
	}
	for (const FKConvexElem& One : All.ConvexElems)
	{
		FString Points;
		for (const FVector& Point : One.VertexData)
		{
			Points += (Points.IsEmpty() ? TEXT("") : TEXT(", ")) + Vector(One.GetTransform().TransformPosition(Point) * Scale);
		}
		Add(TEXT("HullCollider"), TEXT("vertices = [") + Points + TEXT("]"), FVector::ZeroVector, FQuat::Identity, true);
	}
	if (!All.GetElementCount())
	{
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(From);
		if (Mesh && Mesh->GetStaticMesh())
		{
			UE_LOG(LogPurr, Warning, TEXT("The match passes through %s: its mesh, %s, has no simple collision. Add one in the Static Mesh Editor (Collision > Add Box Simplified Collision), or set its Collision Preset to NoCollision."),
				*From->GetOwner()->GetActorNameOrLabel(), *Mesh->GetStaticMesh()->GetName());
		}
	}
}

// The first of each kind on the entity itself, where one filter does for them, and the rest for Parts
void FPurrBodies::Put(const TArray<FShape>& Shapes, TArray<FString>& Out)
{
	if (Shapes.IsEmpty())
	{
		return;
	}
	auto Filter = [](const FShape& Shape) { return FString::Printf(TEXT("Box3D.CollisionFilter { category = %lld, mask = %lld }"), Shape.Category, Shape.Mask); };
	TSet<FString> Has;
	FString Rest;
	for (const FShape& Shape : Shapes)
	{
		const FString Text = FString::Printf(TEXT("Box3D.%s { %s }"), Shape.Kind, *Shape.Fields);
		if (Shape.Category == Shapes[0].Category && Shape.Mask == Shapes[0].Mask && !Has.Contains(Shape.Kind))
		{
			Has.Add(Shape.Kind);
			Out.Add(Text);
			continue;
		}
		Rest += FString::Printf(TEXT("        Spawn(Box3D.Part { of = this }, %s, %s);\n"), *Text, *Filter(Shape));
	}
	Out.Add(Filter(Shapes[0]));
	if (!Rest.IsEmpty())
	{
		Out.Add(FString::Printf(TEXT("PurrParts { Which = %d }"), More.AddUnique(Rest)));
	}
}

TArray<FString> FPurrBodies::Of(const AActor* Actor)
{
	const FTransform In(Actor->GetActorQuat(), Actor->GetActorLocation());
	TArray<FShape> Found;
	TInlineComponentArray<UPrimitiveComponent*> Components(Actor);
	for (const UPrimitiveComponent* One : Components)
	{
		Shapes(One, One->GetComponentTransform(), In, Found);
	}
	const UPurrBodyComponent* Is = Actor->FindComponentByClass<UPurrBodyComponent>();
	TArray<FString> Out;
	if (!Is && Found.IsEmpty() && !Actor->FindComponentByClass<UPurrCharacterMovement>())
	{
		return Out;
	}
	if (Found.IsEmpty())
	{
		UE_LOG(LogPurr, Warning, TEXT("%s has a Purr Body and no collision, so it meets nothing. Add a Box, Sphere or Capsule Collision, or a Static Mesh with simple collision, and set its Collision Preset to one that blocks."), *Actor->GetActorNameOrLabel());
	}
	if (Actor->FindComponentByClass<UPurrCharacterMovement>() && !Found.ContainsByPredicate([](const FShape& Shape) { return !FCString::Strcmp(Shape.Kind, TEXT("Capsule")); }))
	{
		UE_LOG(LogPurr, Warning, TEXT("%s has a Purr Character Movement and no capsule, so it walks through everything. Make its root a Capsule Collision, with the Collision Preset Pawn."), *Actor->GetActorNameOrLabel());
	}
	const USceneComponent* Root = Actor->GetRootComponent();
	const bool bDynamic = Is && Is->Type == EPurrBodyType::Dynamic;
	FString Body = FString::Printf(TEXT("Box3D.Body { type = Box3D.BodyType.%s"), bDynamic ? TEXT("Dynamic") : Is || !Root || Root->Mobility == EComponentMobility::Movable ? TEXT("Kinematic") : TEXT("Static"));
	if (Is)
	{
		Body += FString::Printf(TEXT(", mass = %s, gravityScale = %s, linearDamping = %s, angularDamping = %s, bullet = %s"), *Number(Is->Mass), *Number(Is->GravityScale), *Number(Is->LinearDamping),
			*Number(Is->AngularDamping), Said(Is->bUseCCD));
	}
	Out.Add(Body + TEXT(" }"));
	Out.Add(TEXT("Box3D.Target"));
	if (Is && (Is->bLockXTranslation || Is->bLockYTranslation || Is->bLockZTranslation || Is->bLockXRotation || Is->bLockYRotation || Is->bLockZRotation))
	{
		Out.Add(FString::Printf(TEXT("Box3D.BodySettings { sleepSpeed = 5, lockPositionX = %s, lockPositionY = %s, lockPositionZ = %s, lockRotationX = %s, lockRotationY = %s, lockRotationZ = %s }"),
			Said(Is->bLockXTranslation), Said(Is->bLockYTranslation), Said(Is->bLockZTranslation), Said(Is->bLockXRotation), Said(Is->bLockYRotation), Said(Is->bLockZRotation)));
	}
	Put(Found, Out);
	return Out;
}

TArray<FString> FPurrBodies::Of(const UClass* Class)
{
	if (!Scene)
	{
		Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetCreateDefaultLighting(false).SetCreatePhysicsScene(false).SetTransactional(false).AllowAudioPlayback(false));
	}
	FActorSpawnParameters How;
	How.ObjectFlags = RF_Transient;
	How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* One = Scene->GetWorld()->SpawnActor<AActor>(const_cast<UClass*>(Class), FTransform::Identity, How);
	if (!One)
	{
		return {};
	}
	TArray<FString> Out = Of(One);
	if (const UPhysicsConstraintComponent* Holds = One->FindComponentByClass<UPhysicsConstraintComponent>())
	{
		UE_LOG(LogPurr, Warning, TEXT("%s's %s holds it only where the level has it: the match makes no joint for one that code spawns yet."), *Purr::CodeName(*Class), *Holds->GetName());
	}
	One->Destroy();
	return Out;
}

FString FPurrBodies::Scenery(UWorld* Level)
{
	TArray<const UPrimitiveComponent*> All;
	for (TActorIterator<AActor> Actor(Level); Actor; ++Actor)
	{
		const AActor* Top = *Actor;
		while (Top && !Top->IsA<ASimulatedActor>())
		{
			Top = Top->GetAttachParentActor();
		}
		if (Top || Actor->IsA<APawn>() || Actor->IsEditorOnly())
		{
			continue;
		}
		TInlineComponentArray<UPrimitiveComponent*> Components(*Actor);
		for (const UPrimitiveComponent* One : Components)
		{
			if (!One->IsEditorOnly() && One->IsRegistered() && CollisionEnabledHasPhysics(One->GetCollisionEnabled())
				&& (Answers(One, ECR_Block) & (1 << ECC_WorldDynamic | 1 << ECC_Pawn | 1 << ECC_PhysicsBody)))
			{
				All.Add(One);
			}
		}
	}
	// The same level is the same text
	All.Sort([](const UPrimitiveComponent& A, const UPrimitiveComponent& B) { return A.GetPathName() < B.GetPathName(); });
	FString Out;
	bool bLand = false;
	for (const UPrimitiveComponent* One : All)
	{
		bLand |= One->GetClass()->GetName().StartsWith(TEXT("Landscape"));
		TArray<FTransform> Places = { One->GetComponentTransform() };
		if (const UInstancedStaticMeshComponent* Many = Cast<UInstancedStaticMeshComponent>(One))
		{
			Places.SetNum(Many->GetInstanceCount());
			for (int32 i = 0; i < Places.Num(); i++)
			{
				Many->GetInstanceTransform(i, Places[i], true);
			}
		}
		for (const FTransform& Place : Places)
		{
			const FTransform In(Place.GetRotation(), Place.GetLocation());
			TArray<FShape> Found;
			Shapes(One, Place, In, Found);
			if (Found.Num())
			{
				TArray<FString> Whole = { FString::Printf(TEXT("Box3D.Body { type = Box3D.BodyType.Static, position = %s, rotation = %s }"), *Vector(In.GetLocation()), *Turn(In.GetRotation())) };
				Put(Found, Whole);
				Out += TEXT("    Spawn(") + FString::Join(Whole, TEXT(", ")) + TEXT(");\n");
			}
		}
	}
	if (bLand)
	{
		UE_LOG(LogPurr, Warning, TEXT("The match doesn't have this level's Landscape yet, so its bodies fall through it. Put Static Meshes or Blocking Volumes where they have to stand."));
	}
	return Out;
}

FString FPurrBodies::Parts() const
{
	FString Out = TEXT("component PurrParts { int Which; }\nevent(EarlySpawned) PurrAddParts(PurrParts parts)\n{\n");
	for (int32 i = 0; i < More.Num(); i++)
	{
		Out += FString::Printf(TEXT("    if (parts.Which == %d)\n    {\n%s    }\n"), i, *More[i]);
	}
	return More.Num() ? Out + TEXT("}\n") : FString();
}
