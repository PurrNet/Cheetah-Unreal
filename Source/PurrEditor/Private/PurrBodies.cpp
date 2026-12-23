#include "PurrBodies.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "LandscapeComponent.h"
#include "LandscapeDataAccess.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeProxy.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PreviewScene.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSettings.h"
#include "PurrWheel.h"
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

	FString Friction(const FPurrWheelFriction& Is)
	{
		return FString::Printf(TEXT("Box3D.WheelFriction { extremumSlip = %s, extremumValue = %s, asymptoteSlip = %s, asymptoteValue = %s, stiffness = %s }"), *Number(Is.ExtremumSlip),
			*Number(Is.ExtremumValue), *Number(Is.AsymptoteSlip), *Number(Is.AsymptoteValue), *Number(Is.Stiffness));
	}

	// The wheel a component goes up and down with
	const UPurrWheelComponent* WheelOver(const USceneComponent* Of)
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

	// How the match's filters are laid out: a bit a channel, the kinds of object in a category. A mask has the channels that
	// stop at the shape in its low half, those it only overlaps in its high one, and that queries may ask of it at all. A
	// sensor's category is in both halves: what stops at its kind comes into it, and what only overlaps its kind too.
	// (compiler/unreal/traces.inc asks by these)
	constexpr int32 Channels = 30;
	constexpr int64 Asked = int64(1) << 62;

	int64 Answers(const UPrimitiveComponent* Of, ECollisionResponse With)
	{
		int64 Mask = 0;
		for (int32 Channel = 0; Channel < Channels; Channel++)
		{
			Mask |= Of->GetCollisionResponseToChannel(ECollisionChannel(Channel)) == With ? int64(1) << Channel : 0;
		}
		return Mask;
	}

	// What stops at it, or for one that stops no kind of object, a sensor, what comes into it
	int64 Stops(const UPrimitiveComponent* Of)
	{
		const int64 Objects = FPurrBodies::Objects(), Blocks = Answers(Of, ECR_Block);
		return !(Blocks & Objects) ? (Answers(Of, ECR_Overlap) & Objects) | (Blocks & ~Objects) : Of->GetCollisionEnabled() == ECollisionEnabled::QueryOnly ? Blocks & ~Objects : Blocks;
	}

	int64 MaskOf(const UPrimitiveComponent* Of)
	{
		const int64 Low = Stops(Of), Sees = Answers(Of, ECR_Overlap);
		return Low || Sees ? Low | Sees << 32 | Asked : 0;
	}

	// A Landscape's collision, a component of it at a time, as a height field: the heights its own component has at each
	// point of its collision's grid (every `CollisionScale`th of the component's). Box3D's field stands along its y, so
	// the body is turned for Unreal's z, its rows going along the component's -y from its far edge. Empty where the
	// component has no Landscape, or its heights aren't loaded.
	FString Ground(const ULandscapeHeightfieldCollisionComponent* Land)
	{
		const ALandscapeProxy* Proxy = Land->GetLandscapeProxy();
		ULandscapeComponent* Render = Land->GetRenderComponent();
		const int32 Quads = Land->CollisionSizeQuads;
		const int32 Step = FMath::Max(1, FMath::RoundToInt(Land->CollisionScale));
		if (!Proxy || !Render || Quads < 1 || (Quads + 1) * (Quads + 1) > 2049 * 2049 || Quads * Step > Render->ComponentSizeQuads)
		{
			return FString();
		}
		const FTransform& Place = Land->GetComponentTransform();
		const FVector Scale = Place.GetScale3D();
		const FVector Corner = Place.TransformPosition(FVector(0, Quads * Step, 0));
		const int32 Side = Quads + 1;
		FLandscapeComponentDataInterface Data(Render);
		TArray<double> Heights;
		TArray<bool> Found;
		for (int32 Row = 0; Row < Side; Row++)
		{
			for (int32 Column = 0; Column < Side; Column++)
			{
				const int32 X = Column * Step, Y = (Quads - Row) * Step;
				Found.Add(Data.GetRawHeightData() != nullptr);
				Heights.Add(Found.Last() ? Data.GetWorldVertex(X, Y).Z - Corner.Z : 0);
			}
		}
		if (!Found.Contains(true))
		{
			UE_LOG(LogPurr, Warning, TEXT("The match has no ground where %s's %s is: Unreal gave none of its heights. Open the level once with the Landscape loaded, and press Play again."),
				*Proxy->GetActorNameOrLabel(), *Land->GetName());
			return FString();
		}
		double Low = 0, High = 0;
		FString Points;
		for (int32 i = 0; i < Heights.Num(); i++)
		{
			Low = i ? FMath::Min(Low, Heights[i]) : Heights[i];
			High = i ? FMath::Max(High, Heights[i]) : Heights[i];
			// A float's text, as a list of floats has its values
			FString Height = Number(Heights[i]);
			Height += Height.Contains(TEXT(".")) || Height.Contains(TEXT("e")) ? TEXT("") : TEXT(".0");
			Points += (i ? TEXT(", ") : TEXT("")) + Height;
		}
		FString Holes;
		if (Found.Contains(false))
		{
			for (int32 Row = 0; Row < Quads; Row++)
			{
				for (int32 Column = 0; Column < Quads; Column++)
				{
					const int32 At = Column + Row * Side;
					const bool bHole = !Found[At] || !Found[At + 1] || !Found[At + Side] || !Found[At + Side + 1];
					Holes += (Holes.IsEmpty() ? TEXT("") : TEXT(", ")) + FString(bHole ? TEXT("1") : TEXT("0"));
				}
			}
			Holes = TEXT(", holes = [") + Holes + TEXT("]");
		}
		const UPhysicalMaterial* Is = Land->BodyInstance.GetSimplePhysicalMaterial();
		const FQuat Up = Place.GetRotation() * FQuat(FVector(1, 0, 0), UE_HALF_PI);
		return FString::Printf(TEXT("    Spawn(Box3D.Body { type = Box3D.BodyType.Static, position = %s, rotation = %s }, Box3D.HeightFieldCollider { heights = [%s]%s, columns = %d, rows = %d, ")
			TEXT("scale = float3(%s, 1, %s), minimumHeight = %s, maximumHeight = %s, friction = %s, bounce = %s }, Box3D.CollisionFilter { category = %lld, mask = %lld });\n"),
			*Vector(Corner), *Turn(Up), *Points, *Holes, Side, Side, *Number(Step * Scale.X), *Number(Step * Scale.Y), *Number(Low), *Number(High),
			*Number(Is ? Is->Friction : 0.7), *Number(Is ? Is->Restitution : 0.3), int64(1) << Land->GetCollisionObjectType(), MaskOf(Land));
	}
}

FPurrBodies::FPurrBodies() = default;
FPurrBodies::~FPurrBodies()
{
	if (AActor* Last = Sample.Get())
	{
		Last->Destroy();
	}
}

int64 FPurrBodies::Objects()
{
	int64 Mask = 0;
	for (int32 Channel = 0; Channel < Channels; Channel++)
	{
		Mask |= UEngineTypes::ConvertToObjectType(ECollisionChannel(Channel)) != ObjectTypeQuery_MAX ? int64(1) << Channel : 0;
	}
	return Mask;
}

bool FPurrBodies::Any(UWorld* Level)
{
	for (TActorIterator<ASimulatedActor> Actor(Level); Actor; ++Actor)
	{
		if (Actor->FindComponentByClass<UPurrBodyComponent>() || Actor->FindComponentByClass<UPurrWheelComponent>())
		{
			return true;
		}
	}
	return false;
}

// `At`: where its geometry is. `In`: where the body is, with no scale. `bStatic`: the body is scenery's
void FPurrBodies::Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out, bool bStatic) const
{
	const ECollisionEnabled::Type Enabled = From->GetCollisionEnabled();
	UBodySetup* Setup = Enabled == ECollisionEnabled::NoCollision ? nullptr : const_cast<UPrimitiveComponent*>(From)->GetBodySetup();
	const int64 Sees = Answers(From, ECR_Overlap) & Objects();
	const bool bSensor = !(Answers(From, ECR_Block) & Objects());
	if (!Setup || !MaskOf(From))
	{
		return;
	}
	if (From->GetCollisionObjectType() >= Channels)
	{
		UE_LOG(LogPurr, Error, TEXT("The match passes through %s's %s: its Object Type is past the project's 16th channel of its own, and the match has room for 16. Give it one of the first 16 in Project Settings > Collision."),
			*From->GetOwner()->GetActorNameOrLabel(), *From->GetName());
		return;
	}
	FShape Shape;
	Shape.Category = int64(1) << From->GetCollisionObjectType();
	// One that stops some kinds of object and lets others come into it is two shapes: itself, and a sensor for those
	const int64 Twin = bTouches && !bStatic && !bSensor && From->GetGenerateOverlapEvents() ? Sees : 0;
	Shape.Beside = Twin ? FString::Printf(TEXT("UnrealSees { kinds = %lld }"), Twin) : FString();
	Shape.Category |= bSensor ? Shape.Category << 32 : 0;
	Shape.Mask = MaskOf(From);
	const UPhysicalMaterial* Is = FBodyInstance::GetSimplePhysicalMaterial(&From->BodyInstance, const_cast<UPrimitiveComponent*>(From), Setup);
	// Unreal's density is in grams a cubic centimeter, and the match's units are centimeters and kilograms
	const FString Friction = FString::Printf(TEXT("friction = %s, bounce = %s"), *Number(Is ? Is->Friction : 0.7), *Number(Is ? Is->Restitution : 0.3));
	const FString Sensor = FString::Printf(TEXT(", density = 0, %s, sensor = true"), *Friction); // What weighs is what stops
	const FString Made = bSensor ? Sensor : FString::Printf(TEXT(", density = %s, %s, sensor = false"), *Number((Is ? Is->Density : 1) * 0.001), *Friction);
	const FTransform Whole = FTransform(At.GetRotation(), At.GetLocation()).GetRelativeTransform(In);
	const FVector Scale = At.GetScale3D();
	auto Add = [&](const TCHAR* Kind, const FString& Fields, const FVector& Center, const FQuat& Rotation, bool bTurns)
	{
		Shape.Kind = Kind;
		const FString There = Fields + TEXT(", offset = ") + Vector(Whole.TransformPosition(Center)) + (bTurns ? TEXT(", rotation = ") + Turn(Whole.GetRotation() * Rotation) : FString());
		Shape.Fields = There + Made;
		Out.Add(Shape);
		if (Twin)
		{
			Out.Add({ Kind, There + Sensor, Shape.Category | Shape.Category << 32, Twin, FString::Printf(TEXT("UnrealTwin { kind = %lld }"), Shape.Category) });
		}
	};
	// A mesh whose collision is its triangles (Use Complex Collision As Simple): a MeshCollider of them, on scenery only,
	// as Box3D has meshes on static bodies only. Its winding is Unreal's, which is Box3D's (as Unity's is)
	UStaticMesh* Model = Cast<UStaticMeshComponent>(From) ? Cast<UStaticMeshComponent>(From)->GetStaticMesh() : nullptr;
	if (Setup->CollisionTraceFlag == CTF_UseComplexAsSimple && Model)
	{
		FTriMeshCollisionData Data;
		if (!bStatic || bSensor || !Model->GetPhysicsTriMeshData(&Data, false) || Data.Vertices.Num() < 3 || Data.Vertices.Num() > 65536 || Data.Indices.IsEmpty()
			|| Data.Indices.Num() > 65536)
		{
			UE_LOG(LogPurr, Warning, TEXT("The match passes through %s: its mesh, %s, collides by its triangles, which the match has %s. Give it simple collision in the Static Mesh Editor (Collision > Add Box Simplified Collision), and set its Collision Complexity to Project Default."),
				*From->GetOwner()->GetActorNameOrLabel(), *Model->GetName(), !bStatic ? TEXT("only for scenery, not a simulated Actor") : bSensor ? TEXT("only for what blocks")
				: TEXT("only up to 65,536 points and triangles"));
			return;
		}
		FString Points, Corners;
		for (const FVector3f& Point : Data.Vertices)
		{
			Points += (Points.IsEmpty() ? TEXT("") : TEXT(", ")) + Vector(FVector(Point));
		}
		for (const FTriIndices& Three : Data.Indices)
		{
			Corners += FString::Printf(TEXT("%s%d, %d, %d"), Corners.IsEmpty() ? TEXT("") : TEXT(", "), Three.v0, Data.bFlipNormals ? Three.v2 : Three.v1, Data.bFlipNormals ? Three.v1 : Three.v2);
		}
		Shape.Kind = TEXT("MeshCollider");
		Shape.Fields = FString::Printf(TEXT("vertices = [%s], indices = [%s], scale = %s, offset = %s, rotation = %s, friction = %s, bounce = %s"), *Points, *Corners, *Vector(Scale),
			*Vector(Whole.GetLocation()), *Turn(Whole.GetRotation()), *Number(Is ? Is->Friction : 0.7), *Number(Is ? Is->Restitution : 0.3));
		Out.Add(Shape);
		return;
	}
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
	auto Its = [](const FShape& Shape) { return FString::Printf(TEXT("Box3D.CollisionFilter { category = %lld, mask = %lld }"), Shape.Category, Shape.Mask); };
	TSet<FString> Has;
	FString Rest;
	for (const FShape& Shape : Shapes)
	{
		const FString Text = FString::Printf(TEXT("Box3D.%s { %s }"), Shape.Kind, *Shape.Fields);
		if (Shape.Category == Shapes[0].Category && Shape.Mask == Shapes[0].Mask && Shape.Beside == Shapes[0].Beside && !Has.Contains(Shape.Kind))
		{
			Has.Add(Shape.Kind);
			Out.Add(Text);
			continue;
		}
		Rest += FString::Printf(TEXT("        Spawn(Box3D.Part { of = this }, %s, %s%s);\n"), *Text, *Its(Shape), *(Shape.Beside.IsEmpty() ? FString() : TEXT(", ") + Shape.Beside));
	}
	Out.Add(Its(Shapes[0]));
	if (!Shapes[0].Beside.IsEmpty())
	{
		Out.Add(Shapes[0].Beside);
	}
	if (!Rest.IsEmpty())
	{
		const int32 Which = More.AddUnique(Rest);
		(bMaking && bScales ? Spawned : InLevel).Add(Which);
		Out.Add(FString::Printf(TEXT("PurrParts { Which = %d }"), Which));
	}
}

// Its wheels, in the order of their names. Category: what their body is, to what they stand on
void FPurrBodies::Roll(const AActor* Actor, bool bBody, int64 Category, TArray<FWheel>& Out)
{
	TInlineComponentArray<UPurrWheelComponent*> Wheels(Actor);
	Wheels.Sort([](const UPurrWheelComponent& A, const UPurrWheelComponent& B) { return A.GetFName().LexicalLess(B.GetFName()); });
	if (Wheels.Num() && !Actor->FindComponentByClass<UPurrBodyComponent>())
	{
		UE_LOG(LogPurr, Error, TEXT("%s has a Purr Wheel, %s, and no Purr Body, so its wheels hold nothing up. Add a Purr Body to the Actor, beside its wheels."), *Actor->GetActorNameOrLabel(), *Wheels[0]->GetName());
	}
	for (const UPurrWheelComponent* Wheel : Wheels)
	{
		if (Wheel == Actor->GetRootComponent())
		{
			UE_LOG(LogPurr, Error, TEXT("%s is the root of %s, which the match moves as the Actor and not as a wheel, so it leaves it out. Give the Actor another root, its body's collision or mesh, and attach the wheel to that."),
				*Wheel->GetName(), *Actor->GetActorNameOrLabel());
			continue;
		}
		if (const UPurrWheelComponent* Over = WheelOver(Wheel))
		{
			UE_LOG(LogPurr, Error, TEXT("%s's wheel %s is attached under another, %s, whose turns would carry it off its place. Attach it to the Actor's root."), *Actor->GetActorNameOrLabel(), *Wheel->GetName(), *Over->GetName());
		}
		if (!bBody)
		{
			continue; // A part of no body is gone at the match's first step
		}
		const Purr::FWheelState Is = Wheel->Made();
		FWheel One;
		One.Is = Wheel;
		One.Name = FString::Printf(TEXT("PurrWheel%d"), Out.Num());
		// Box3D's wheel has its suspension along its y and rolls along its z: the Actor's z and x
		One.Text = FString::Printf(TEXT("entity %s { Box3D.Part { of = this.root }; Box3D.Wheel { center = %s, rotation = quaternion(0.5, 0.5, 0.5, 0.5), radius = %s, mass = %s, dampingRate = %s, suspensionDistance = %s, "),
			*One.Name, *Vector(FVector(Is.Center)), *Number(Is.Radius), *Number(Is.Mass), *Number(Is.DampingRate), *Number(Is.SuspensionDistance))
			+ FString::Printf(TEXT("forceAppPointDistance = %s, spring = %s, damper = %s, targetPosition = %s, forwardFriction = %s, sidewaysFriction = %s, "), *Number(Is.ForceHeight), *Number(Is.Spring),
			*Number(Is.Damper), *Number(Is.TargetPosition), *Friction(Is.ForwardFriction), *Friction(Is.SidewaysFriction))
			// 5 m a second, as Unity's has it: below it a wheel takes smaller steps
			+ FString::Printf(TEXT("substepSpeed = 500, category = %lld, mask = %lld, enabled = %s, expansionLimited = %s }; "), Category, Is.Mask, Said(Is.bEnabled), Said(Is.bExpansionLimited))
			+ FString::Printf(TEXT("UPurrWheelComponent { Which = %llu, Turn = %s, Scale = %s, Size = %s }; }"), Purr::WheelKey(*Wheel), *Turn(FQuat(Is.Turn)), *Number(Is.Scale), *Vector(FVector(Is.Size)));
		Out.Add(One);
	}
}

// Whether its own code, or a component's of it, gives it a mesh
bool FPurrBodies::Shaped(const AActor* Actor) const
{
	const auto Gives = [this](const UClass* Class)
	{
		for (; Class; Class = Class->GetSuperClass())
		{
			if (Meshes.Contains(Purr::CodeName(*Class)))
			{
				return true;
			}
		}
		return false;
	};
	return Gives(Actor->GetClass()) || Actor->GetComponents().Array().ContainsByPredicate([&Gives](const UActorComponent* One) { return One && Gives(One->GetClass()); });
}

TArray<FString> FPurrBodies::Of(const AActor* Actor, TArray<FWheel>& Wheels)
{
	Wheels.Reset();
	bMaking = Actor == Sample.Get();
	const FTransform In(Actor->GetActorQuat(), Actor->GetActorLocation());
	TArray<FShape> Found;
	TInlineComponentArray<UPrimitiveComponent*> Components(Actor);
	for (const UPrimitiveComponent* One : Components)
	{
		if (!WheelOver(One)) // A wheel meets the ground by itself: what goes up and down with it is only seen
		{
			Shapes(One, One->GetComponentTransform(), In, Found, false);
		}
	}
	const UPurrBodyComponent* Is = Actor->FindComponentByClass<UPurrBodyComponent>();
	TArray<FString> Out;
	const bool bBody = Is || Found.Num() || Actor->FindComponentByClass<UPurrCharacterMovement>();
	Roll(Actor, bBody, Found.Num() ? Found[0].Category & MAX_uint32 : int64(1) << ECC_WorldDynamic, Wheels);
	if (!bBody)
	{
		return Out;
	}
	if (Found.IsEmpty() && !Shaped(Actor))
	{
		UE_LOG(LogPurr, Warning, TEXT("%s has a Purr Body and no collision, so it meets nothing. Add a Box, Sphere or Capsule Collision, or a Static Mesh with simple collision, and set its Collision Preset to one that blocks. For a shape made in the match, call its Purr Body's Set Mesh."), *Actor->GetActorNameOrLabel());
	}
	if (Actor->FindComponentByClass<UPurrCharacterMovement>() && !Found.ContainsByPredicate([](const FShape& Shape) { return !FCString::Strcmp(Shape.Kind, TEXT("Capsule")); }))
	{
		UE_LOG(LogPurr, Warning, TEXT("%s has a Purr Character Movement and no capsule, so it walks through everything. Make its root a Capsule Collision, with the Collision Preset Pawn."), *Actor->GetActorNameOrLabel());
	}
	const USceneComponent* Root = Actor->GetRootComponent();
	const bool bWalks = Actor->FindComponentByClass<UPurrCharacterMovement>() != nullptr, bDynamic = Is && Is->Type == EPurrBodyType::Dynamic && !bWalks;
	if (Is && Is->Type == EPurrBodyType::Dynamic && bWalks)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s's Purr Character Movement moves it, so its Purr Body is taken for a Kinematic one. Set the Purr Body's Type to Kinematic."), *Actor->GetActorNameOrLabel());
	}
	if (Is && Is->bRewind && !bRewinds && GetDefault<UPurrSettings>()->MaxRewind <= 0)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s's Purr Body has Rewind ticked, and the match keeps no past. Set Project Settings > Plugins > PurrNet Cheetah > Max Rewind to the seconds a shot may look back, like 0.5."), *Actor->GetActorNameOrLabel());
	}
	bRewinds |= Is && Is->bRewind;
	FString Body = FString::Printf(TEXT("Box3D.Body { type = Box3D.BodyType.%s"), bDynamic ? TEXT("Dynamic") : Is || !Root || Root->Mobility == EComponentMobility::Movable ? TEXT("Kinematic") : TEXT("Static"));
	if (Is)
	{
		Body += FString::Printf(TEXT(", mass = %s, gravityScale = %s, linearDamping = %s, angularDamping = %s, bullet = %s"), *Number(Is->Mass), *Number(Is->GravityScale), *Number(Is->LinearDamping),
			*Number(Is->AngularDamping), Said(Is->bUseCCD)) + (Is->bRewind ? TEXT(", rewind = true") : TEXT(""));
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

const AActor* FPurrBodies::Make(const UClass* Class)
{
	if (AActor* Last = Sample.Get())
	{
		Last->Destroy();
	}
	if (!Scene)
	{
		Scene = MakeUnique<FPreviewScene>(FPreviewScene::ConstructionValues().SetCreateDefaultLighting(false).SetCreatePhysicsScene(false).SetTransactional(false).AllowAudioPlayback(false));
	}
	FActorSpawnParameters How;
	How.ObjectFlags = RF_Transient;
	How.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* One = Scene->GetWorld()->SpawnActor<AActor>(const_cast<UClass*>(Class), FTransform::Identity, How);
	Sample = One;
	if (const UPhysicsConstraintComponent* Holds = !One ? nullptr : One->FindComponentByClass<UPhysicsConstraintComponent>())
	{
		UE_LOG(LogPurr, Warning, TEXT("%s's %s holds it only where the level has it: the match makes no joint for one that code spawns yet."), *Purr::CodeName(*Class), *Holds->GetName());
	}
	return One;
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
			// What stops a body, or what a trace is for: glass that is Query Only and blocks Visibility
			const int64 Meets = Answers(One, ECR_Block) & (~Objects() | (CollisionEnabledHasPhysics(One->GetCollisionEnabled()) ? 1 << ECC_WorldDynamic | 1 << ECC_Pawn | 1 << ECC_PhysicsBody : 0));
			if (!One->IsEditorOnly() && One->IsRegistered() && One->GetCollisionEnabled() != ECollisionEnabled::NoCollision && Meets)
			{
				All.Add(One);
			}
		}
	}
	// The same level is the same text
	All.Sort([](const UPrimitiveComponent& A, const UPrimitiveComponent& B) { return A.GetPathName() < B.GetPathName(); });
	FString Out;
	for (const UPrimitiveComponent* One : All)
	{
		if (const ULandscapeHeightfieldCollisionComponent* Land = Cast<ULandscapeHeightfieldCollisionComponent>(One))
		{
			Out += Ground(Land);
			continue;
		}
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
			Shapes(One, Place, In, Found, true);
			if (Found.Num())
			{
				TArray<FString> Whole = { FString::Printf(TEXT("Box3D.Body { type = Box3D.BodyType.Static, position = %s, rotation = %s }"), *Vector(In.GetLocation()), *Turn(In.GetRotation())) };
				Put(Found, Whole);
				Out += TEXT("    Spawn(") + FString::Join(Whole, TEXT(", ")) + TEXT(");\n");
			}
		}
	}
	return Out;
}

FString FPurrBodies::Parts() const
{
	// A class spawned at a scale has its shapes sized by it (put_rescale), its parts' too
	auto Handler = [this](const TSet<int32>& Its, const TCHAR* Head, const TCHAR* With)
	{
		FString Out;
		for (int32 i = 0; i < More.Num(); i++)
		{
			if (Its.Contains(i))
			{
				Out += FString::Printf(TEXT("    if (parts.Which == %d)\n    {\n%s    }\n"), i, *More[i].Replace(TEXT(");\n"), With));
			}
		}
		return Out.IsEmpty() ? Out : FString(Head) + TEXT("\n{\n") + Out + TEXT("}\n");
	};
	return More.IsEmpty() ? FString() : TEXT("component PurrParts { int Which; }\n")
		+ Handler(InLevel, bScales ? TEXT("event(EarlySpawned) PurrAddParts(PurrParts parts, without UnrealMadeAt)") : TEXT("event(EarlySpawned) PurrAddParts(PurrParts parts)"), TEXT(");\n"))
		+ Handler(Spawned, TEXT("event(EarlySpawned) PurrAddMadeParts(PurrParts parts, UnrealMadeAt made, Transform at)"), TEXT(", made, Transform { localScale = at.localScale });\n"));
}
