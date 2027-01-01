#include "PurrBodies.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "AnimationRuntime.h"
#include "Chaos/PhysicalMaterials.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "Hash/xxhash.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeProxy.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PreviewScene.h"
#include "PurrAnimBake.h"
#include "PurrBody.h"
#include "PurrCar.h"
#include "PurrCharacterMovement.h"
#include "PurrGround.h"
#include "PurrJoints.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSaid.h"
#include "PurrSettings.h"
#include "PurrText.h"
#include "PurrWheel.h"
#include "PurrWhole.h"
#include "Simulated.h"

using namespace PurrText;

namespace
{
	// How a Physical Material mixes with another's, where that isn't the average, which is the match's own way (UnrealPhysics in
	// lower.c). Asked of Chaos' material: in 5.8 it has the Combine Mode with its Override box off too, and never the project's
	TArray<FString> MixingOf(const UPhysicalMaterial* Is)
	{
		using EMode = Chaos::FChaosPhysicsMaterial::ECombineMode;
		static const auto Named = [](EMode Mode) { return Mode == EMode::Min ? TEXT("Minimum") : Mode == EMode::Multiply ? TEXT("Multiply") : TEXT("Maximum"); };
		const Chaos::FChaosPhysicsMaterial* Has = Is ? const_cast<UPhysicalMaterial*>(Is)->GetPhysicsMaterial().Get() : nullptr;
		TArray<FString> Says;
		if (Has && Has->FrictionCombineMode != EMode::Avg)
		{
			Says.Add(FString(TEXT("friction = Box3D.Mix.")) + Named(Has->FrictionCombineMode));
		}
		if (Has && Has->RestitutionCombineMode != EMode::Avg)
		{
			Says.Add(FString(TEXT("bounce = Box3D.Mix.")) + Named(Has->RestitutionCombineMode));
		}
		return Says.IsEmpty() ? TArray<FString>() : TArray<FString>{ TEXT("Box3D.Mixing { ") + FString::Join(Says, TEXT(", ")) + TEXT(" }") };
	}

	FString Friction(const FPurrWheelFriction& Is)
	{
		return FString::Printf(TEXT("Box3D.WheelFriction { extremumSlip = %s, extremumValue = %s, asymptoteSlip = %s, asymptoteValue = %s, stiffness = %s }"), *Number(Is.ExtremumSlip),
			*Number(Is.ExtremumValue), *Number(Is.AsymptoteSlip), *Number(Is.AsymptoteValue), *Number(Is.Stiffness));
	}

	// How the match's filters are laid out: a bit a channel, the kinds of object in a category. A mask has the channels that
	// stop at the shape in its low half, those it only overlaps in its high one, and that queries may ask of it at all. A
	// sensor's category is in both halves: what stops at its kind comes into it, and what only overlaps its kind too.
	// (compiler/unreal/traces.inc asks by these)
	constexpr int32 Channels = 30;
	constexpr int64 Asked = int64(1) << 62;
	constexpr int64 AskedByKinds = int64(1) << 30; // It blocks kinds of object and stops none: which is beside it (UnrealAsks)

	int64 Answers(const UPrimitiveComponent* Of, ECollisionResponse With)
	{
		int64 Mask = 0;
		for (int32 Channel = 0; Channel < Channels; Channel++)
		{
			Mask |= Of->GetCollisionResponseToChannel(ECollisionChannel(Channel)) == With ? int64(1) << Channel : 0;
		}
		return Mask;
	}

	// Whether queries ask of a component and whether it stops what it blocks. Of one shape of it, whose mesh has it for one of
	// the two alone, both must say so. A probe is neither in the match
	ECollisionEnabled::Type Works(const UPrimitiveComponent* Of, ECollisionEnabled::Type Own = ECollisionEnabled::QueryAndPhysics)
	{
		const ECollisionEnabled::Type Is = Of->GetCollisionEnabled();
		const bool bAsked = CollisionEnabledHasQuery(Is) && CollisionEnabledHasQuery(Own), bStops = CollisionEnabledHasPhysics(Is) && CollisionEnabledHasPhysics(Own);
		return bAsked ? bStops ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::QueryOnly : bStops ? ECollisionEnabled::PhysicsOnly : ECollisionEnabled::NoCollision;
	}

	// What stops at it, or for one that stops no kind of object, a sensor, what comes into it
	int64 Stops(const UPrimitiveComponent* Of, ECollisionEnabled::Type How)
	{
		const int64 Objects = FPurrBodies::Objects(), Blocks = Answers(Of, ECR_Block);
		return !(Blocks & Objects) ? (Answers(Of, ECR_Overlap) & Objects) | (Blocks & ~Objects) : How == ECollisionEnabled::QueryOnly ? Blocks & ~Objects : Blocks;
	}

	// The kinds of object one that is Query Only blocks, whose channels a trace may ask on. None of another
	int64 Kinds(const UPrimitiveComponent* Of, ECollisionEnabled::Type How)
	{
		return How == ECollisionEnabled::QueryOnly ? Answers(Of, ECR_Block) & FPurrBodies::Objects() : 0;
	}

	int64 MaskOf(const UPrimitiveComponent* Of, ECollisionEnabled::Type How)
	{
		if (How == ECollisionEnabled::PhysicsOnly) // No trace finds it, and nothing hears what comes into it
		{
			return Answers(Of, ECR_Block) & FPurrBodies::Objects();
		}
		const int64 Low = Stops(Of, How), Sees = Answers(Of, ECR_Overlap);
		return Low || Sees || Kinds(Of, How) ? Low | Sees << 32 | Asked | (Kinds(Of, How) ? AskedByKinds : 0) : 0;
	}

	TArray<FString> Both(TArray<FString> One, const TArray<FString>& Other)
	{
		One.Append(Other);
		return One;
	}

	FString AsksOf(int64 Blocked)
	{
		return FString::Printf(TEXT("UnrealAsks { kinds = %lld }"), Blocked);
	}

	// It has no Purr Body, so it stands where it's put
	bool Stands(const AActor* Actor)
	{
		return !Actor->FindComponentByClass<UPurrBodyComponent>() && !Actor->FindComponentByClass<UPurrCharacterMovement>();
	}

	// Scenery's that stops a body, or that a trace is for: glass that is Query Only and blocks Visibility, or Pawns
	bool IsMet(const UPrimitiveComponent* One)
	{
		const int64 Meets = Answers(One, ECR_Block) & ((CollisionEnabledHasQuery(One->GetCollisionEnabled()) ? -1 : 0) | (CollisionEnabledHasPhysics(One->GetCollisionEnabled()) ? 1 << ECC_WorldDynamic | 1 << ECC_Pawn | 1 << ECC_PhysicsBody : 0));
		return !One->IsEditorOnly() && One->IsRegistered() && One->GetCollisionEnabled() != ECollisionEnabled::NoCollision && Meets;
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

// A file of the build's, named by what it holds, so what two things share is there once
FString FPurrBodies::Asset(const TCHAR* Kind, const TCHAR* Ending, TArray<uint8>&& Bytes) const
{
	const FXxHash128 Hash = FXxHash128::HashBuffer(Bytes.GetData(), Bytes.Num());
	const FString Name = FString::Printf(TEXT("%s_%016llx%016llx"), Kind, Hash.HashHigh, Hash.HashLow), File = TEXT("meshes/") + Name + Ending;
	if (Reading)
	{
		Reading->Uses.Add(File);
	}
	Files.FindOrAdd(File, MoveTemp(Bytes));
	return Name;
}

FString FPurrBodies::Assets() const
{
	FString Out;
	for (const TPair<FString, TArray<uint8>>& One : Files)
	{
		Out += FString::Printf(TEXT("asset List<byte> %s = \"%s\";\n"), *FPaths::GetBaseFilename(One.Key), *One.Key);
	}
	return Out;
}

// Its triangles, as packages/box3d/bridge.c reads a mesh. Points that are the same are one, as render vertices that differ
// by their normals or UVs are here, so that Box3D knows which triangles share an edge and nothing trips over one
FString FPurrBodies::Triangles(UStaticMesh* Model) const
{
	if (const FString* Had = Meshed.Find(Model)) // However many places have it
	{
		if (Reading && !Had->IsEmpty())
		{
			Reading->Uses.Add(TEXT("meshes/") + *Had + TEXT(".mesh"));
		}
		return *Had;
	}
	FString& Its = Meshed.Add(Model);
	FTriMeshCollisionData Of;
	if (!Model->GetPhysicsTriMeshData(&Of, false))
	{
		return Its;
	}
	TArray<FVector3f> Points;
	TMap<FVector3f, int32> Numbers;
	TArray<int32> Which;
	for (const FVector3f& Point : Of.Vertices)
	{
		int32& At = Numbers.FindOrAdd(Point, INDEX_NONE);
		At = At == INDEX_NONE ? Points.Add(Point) : At;
		Which.Add(At);
	}
	TArray<int32> Corners;
	for (const FTriIndices& Three : Of.Indices)
	{
		const int32 A = Which[Three.v0], B = Which[Of.bFlipNormals ? Three.v2 : Three.v1], C = Which[Of.bFlipNormals ? Three.v1 : Three.v2];
		if (A != B && B != C && C != A)
		{
			Corners.Append({ A, B, C });
		}
	}
	if (Corners.IsEmpty())
	{
		return Its;
	}
	const uint32 Head[] = { 1, uint32(Points.Num()), uint32(Corners.Num()), 0 };
	TArray<uint8> Bytes;
	Bytes.Append(reinterpret_cast<const uint8*>("PURRMESH"), 8);
	Bytes.Append(reinterpret_cast<const uint8*>(Head), sizeof Head);
	Bytes.Append(reinterpret_cast<const uint8*>(Points.GetData()), Points.Num() * sizeof(FVector3f));
	Bytes.Append(reinterpret_cast<const uint8*>(Corners.GetData()), Corners.Num() * sizeof(int32));
	Its = Asset(TEXT("UnrealMesh"), TEXT(".mesh"), MoveTemp(Bytes));
	return Its;
}

bool FPurrBodies::Simulates(const AActor* Actor)
{
	const UPurrBodyComponent* Body = Actor->FindComponentByClass<UPurrBodyComponent>();
	return Body && Body->Type == EPurrBodyType::Dynamic && !Actor->FindComponentByClass<UPurrCharacterMovement>();
}

bool FPurrBodies::HasMet(const AActor& Actor)
{
	TInlineComponentArray<UPrimitiveComponent*> Components(&Actor);
	return Components.ContainsByPredicate([](const UPrimitiveComponent* One) { return IsMet(One); });
}

bool FPurrBodies::Any(const UClass* Class)
{
	bool bAny = false;
	AActor::ForEachComponentOfActorClassDefault<UActorComponent>(const_cast<UClass*>(Class), [&bAny](const UActorComponent* Part)
	{
		bAny = Part->IsA<UPurrBodyComponent>() || Part->IsA<UPurrWheelComponent>();
		return !bAny;
	});
	return bAny;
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

FString FPurrBodies::FShape::Filter() const
{
	return FString::Printf(TEXT("Box3D.CollisionFilter { category = %lld, mask = %lld%s }"), Category, Mask, bUnheard ? TEXT(", unheard = true") : TEXT(""));
}

// `At`: where its geometry is. `In`: where the body is, with no scale. `bStatic`: the body is scenery's
void FPurrBodies::Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out, bool bStatic) const
{
	if (!Named.Contains(From) && (Works(From) == ECollisionEnabled::NoCollision || !(bOpen || MaskOf(From, Works(From)))))
	{
		return;
	}
	if (From->GetCollisionObjectType() >= Channels)
	{
		Passes(From, TEXT("its Object Type is past the project's 16th channel of its own, and the match has room for 16. Give it one of the first 16 in Project Settings > Collision"), true);
		return;
	}
	const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(From);
	if (!Skin)
	{
		if (UBodySetup* Setup = const_cast<UPrimitiveComponent*>(From)->GetBodySetup())
		{
			Shapes(From, Setup, At, In, INDEX_NONE, Out, bStatic);
		}
		return;
	}
	// A body a bone, of its Physics Asset, where the bone is while no animation plays
	const UPhysicsAsset* Asset = Skin->GetPhysicsAsset();
	const USkeletalMesh* Mesh = Skin->GetSkeletalMeshAsset();
	for (int32 i = 0; Asset && Mesh && i < Asset->SkeletalBodySetups.Num(); i++)
	{
		USkeletalBodySetup* Setup = Asset->SkeletalBodySetups[i];
		const int32 Bone = Setup ? Mesh->GetRefSkeleton().FindBoneIndex(Setup->BoneName) : INDEX_NONE;
		if (Bone != INDEX_NONE && Setup->CollisionReponse != EBodyCollisionResponse::BodyCollision_Disabled)
		{
			Shapes(From, Setup, FAnimationRuntime::GetComponentSpaceTransformRefPose(Mesh->GetRefSkeleton(), Bone) * At, In, Animators ? Animators->BoneOf(Skin, Setup->BoneName) : INDEX_NONE, Out, bStatic);
		}
	}
}

void FPurrBodies::Shapes(const UPrimitiveComponent* From, UBodySetup* Setup, const FTransform& At, const FTransform& In, int32 Bone, TArray<FShape>& Out, bool bStatic) const
{
	// Those of a mesh that are for queries or for physics alone, or that weigh nothing, each in turn with all that are like it
	TArray<FAlike, TInlineAllocator<4>> Alikes;
	const bool bTriangles = Setup->GetCollisionTraceFlag() == CTF_UseComplexAsSimple && From->IsA<UStaticMeshComponent>();
	for (int32 i = 0; i < (bTriangles ? 0 : Setup->AggGeom.GetElementCount()); i++)
	{
		Alikes.AddUnique(FAlike(*Setup->AggGeom.GetElement(i)));
	}
	for (const FAlike& One : Alikes)
	{
		if (One.Enabled != ECollisionEnabled::NoCollision)
		{
			Shapes(From, Setup, At, In, Bone, Out, bStatic, One);
		}
	}
	if (Alikes.IsEmpty())
	{
		Shapes(From, Setup, At, In, Bone, Out, bStatic, FAlike());
	}
}

void FPurrBodies::Shapes(const UPrimitiveComponent* From, UBodySetup* Setup, const FTransform& At, const FTransform& In, int32 Bone, TArray<FShape>& Out, bool bStatic, const FAlike& Alike) const
{
	// One whose component is turned off and on by itself (UnrealFitPiece) has all it may be ready, as one whose answers change
	const ECollisionEnabled::Type How = Works(From, Alike.Enabled);
	const bool bNamed = Named.Contains(From), bReady = bOpen || bNamed, bAsked = CollisionEnabledHasQuery(How);
	if (!bNamed && (How == ECollisionEnabled::NoCollision || !(bOpen || MaskOf(From, How))))
	{
		return;
	}
	const int64 Sees = bAsked ? Answers(From, ECR_Overlap) & Objects() : 0;
	const bool bSensor = !bReady && !(Answers(From, ECR_Block) & Objects()), bRides = Bone != INDEX_NONE, bStops = CollisionEnabledHasPhysics(How);
	FShape Shape;
	Shape.Category = int64(1) << From->GetCollisionObjectType();
	// One that stops some kinds of object and lets others come into it is two shapes: itself, and a sensor for those. So is
	// each whose answers change (UnrealAnswer), which has both ready
	const bool bTwin = bTouches && !bStatic && !bSensor && (Sees || (bReady && (bAsked || bNamed))) && From->GetGenerateOverlapEvents();
	Shape.Category |= bSensor ? Shape.Category << 32 : 0;
	Shape.Mask = MaskOf(From, How);
	if (bReady)
	{
		const int64 Blocks = Answers(From, ECR_Block) & (bStops ? -1 : ~Objects()) & (bAsked ? -1 : Objects()), All = Blocks | (bAsked ? Answers(From, ECR_Overlap) << 32 : 0);
		Shape.Mask = All || Kinds(From, How) ? All | (bAsked ? Asked : 0) | (Kinds(From, How) ? AskedByKinds : 0) : 0;
	}
	Shape.Asks = bReady ? 0 : Kinds(From, How);
	Shape.bUnheard = !From->GetGenerateOverlapEvents();
	if (bOpen && !bNamed && bStops != bAsked) // What it never does, whatever it answers from now on
	{
		Shape.Beside.Add(bStops ? FString(TEXT("UnrealStops { }")) : AsksOf(Kinds(From, How)));
	}
	const UPhysicalMaterial* Is = FBodyInstance::GetSimplePhysicalMaterial(&From->BodyInstance, const_cast<UPrimitiveComponent*>(From), Setup);
	// Unreal's density is in grams a cubic centimeter, and the match's units are centimeters and kilograms
	const FString Friction = FString::Printf(TEXT("friction = %s, bounce = %s"), *Number(Is ? Is->Friction : 0.7), *Number(Is ? Is->Restitution : 0.3));
	const double Weighs = bRides || !Alike.bWeighs ? 0 : (Is ? Is->Density : 1) * 0.001;
	Shape.bNamed = bNamed;
	if (!bSensor)
	{
		Shape.Beside.Append(MixingOf(Is));
	}
	const TArray<FString> Beside = Shape.Beside;
	// Whose it is, and where code moves components, its place on that at a scale of 1 and the scale it's made at (UnrealCarryShape)
	const bool bCarried = bNamed && bShifts;
	const auto PieceAt = [&](const FVector& Center, const FQuat& Rotation)
	{
		const ECollisionEnabled::Type Now = Works(From);
		const int32 Never = (CollisionEnabledHasQuery(Alike.Enabled) ? 0 : 1) + (CollisionEnabledHasPhysics(Alike.Enabled) ? 0 : 2); // Whatever its component is
		const FString Which = FString::Printf(TEXT("UnrealPiece { Which = %llu, enabled = %d, mask = %lld, density = %s"), Purr::ComponentKey(*From),
			int32(CollisionEnabledHasQuery(Now)) + int32(CollisionEnabledHasPhysics(Now)) * 2 + Never * 4,
			Answers(From, ECR_Block) | Answers(From, ECR_Overlap) << 32, *Number(Weighs));
		return !bNamed ? TArray<FString>() : TArray<FString>{ Which + (bCarried ? FString::Printf(TEXT(", at = %s, turn = %s, scale = %s"), *Vector(Center), *Turn(Rotation), *Vector(ScaleOnActor(From))) : FString()) + TEXT(" }") };
	};
	const TCHAR* const Off = bNamed && !bAsked && !bStops ? TEXT(", off = true") : TEXT("");
	const FString Sensor = FString::Printf(TEXT(", density = 0, %s, sensor = true%s"), *Friction, bNamed && !bAsked ? TEXT(", off = true") : TEXT("")); // What weighs is what stops
	// One that a pose moves adds no weight: the body would turn otherwise as its arms go up
	const FString Made = bSensor ? Sensor : FString::Printf(TEXT(", density = %s, %s, sensor = false%s"), *Number(!bStops ? 0 : Weighs), *Friction, Off);
	const FTransform Whole = FTransform(At.GetRotation(), At.GetLocation()).GetRelativeTransform(In);
	const FVector Scale = At.GetScale3D(), Actors = bRides ? From->GetOwner()->GetActorScale3D() : FVector::OneVector;
	// Unreal sizes a bone's body by its animation where its setup doesn't skip that, and its mesh is as large along each axis
	const USkeletalBodySetup* const Boned = bRides ? Cast<USkeletalBodySetup>(Setup) : nullptr;
	const bool bKeepsSize = Boned && (Boned->bSkipScaleFromAnimation || !From->GetComponentScale().IsUniform());
	// Size: what its bone's own scale makes larger. Rests: its center before its component's scale
	auto Add = [&](const TCHAR* Kind, const FString& Fields, const FVector& Center, const FQuat& Rotation, bool bTurns, const FVector& Size, const FVector& Rests)
	{
		const TArray<FString> Piece = PieceAt(Rests, Rotation);
		Shape.Beside = Both(Beside, Piece);
		Shape.Kind = Kind;
		Shape.Rides = !bRides ? FString() : FString::Printf(TEXT("Animator.OnBone { animated = this, bone = %d, shape = Animator.BoneShape.%s, scale = %s, center = %s, axis = %s, size = %s, rest = %s }"), Bone,
			!FCString::Strcmp(Kind, TEXT("HullCollider")) ? TEXT("Hull") : Kind, *Vector(Actors), *Vector(Center),
			*Turn(Rotation), *Vector(Size), *Vector(bKeepsSize ? FVector::ZeroVector : Scale / Actors.ComponentMax(FVector(UE_SMALL_NUMBER))));
		const bool bMoves = (bRides || bCarried) && !FCString::Strcmp(Kind, TEXT("HullCollider")); // Cooked once, as it is on its bone or its component
		const FString There = Fields + (bMoves ? TEXT(", moveOffset = ") : TEXT(", offset = ")) + Vector(Whole.TransformPosition(Center))
			+ (bTurns ? (bMoves ? TEXT(", moveRotation = ") : TEXT(", rotation = ")) + Turn(Whole.GetRotation() * Rotation) : FString());
		Shape.Fields = There + Made;
		Out.Add(Shape);
		if (bTwin)
		{
			Out.Add({ Kind, There + Sensor, Shape.Category | Shape.Category << 32, Sees, Both({ FString(TEXT("UnrealTwin")) }, Piece), Shape.Rides, bNamed });
		}
	};
	// A mesh whose collision is its triangles (Use Complex Collision As Simple): a MeshCollider of them, on scenery and what
	// has no Purr Body, as Box3D has meshes on static bodies only. Its winding is Unreal's, which is Box3D's (as Unity's is)
	UStaticMesh* Model = Cast<UStaticMeshComponent>(From) ? Cast<UStaticMeshComponent>(From)->GetStaticMesh() : nullptr;
	if (Setup->GetCollisionTraceFlag() == CTF_UseComplexAsSimple && Model)
	{
		const FString Baked = bSensor || !(bStatic || bStill) ? FString() : Notes ? FString(TEXT("read")) : Triangles(Model); // (Which takes a while)
		if (Baked.IsEmpty())
		{
			bPassed = true;
			Passes(From, FString::Printf(TEXT("its mesh, %s, collides by its triangles, which the match has %s. Give it simple collision in the Static Mesh Editor (Collision > Add Box Simplified Collision), and set its Collision Complexity to Simple And Complex"),
				*Model->GetName(), !bStatic && !bStill ? TEXT("only on scenery and Actors with no Purr Body") : bSensor ? TEXT("only for what blocks") : TEXT("only of at least one triangle")));
			return;
		}
		Shape.Beside = Both(Beside, PieceAt(FVector::ZeroVector, FQuat::Identity));
		Shape.Kind = TEXT("MeshCollider");
		Shape.Fields = FString::Printf(TEXT("baked = %s, scale = %s, offset = %s, rotation = %s, friction = %s, bounce = %s"), *Baked, *Vector(Scale),
			*Vector(Whole.GetLocation()), *Turn(Whole.GetRotation()), *Number(Is ? Is->Friction : 0.7), *Number(Is ? Is->Restitution : 0.3)) + Off;
		Out.Add(Shape);
		return;
	}
	const FKAggregateGeom& All = Setup->AggGeom;
	const auto Meets = [&Alike](const FKShapeElem& One) { return FAlike(One) == Alike; };
	for (const FKBoxElem& One : All.BoxElems)
	{
		if (!Meets(One)) continue;
		const FKBoxElem Box = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Box"), TEXT("size = ") + Vector(FVector(Box.X, Box.Y, Box.Z)), Box.Center, Box.Rotation.Quaternion(), true, FVector(Box.X, Box.Y, Box.Z), One.Center);
	}
	for (const FKSphereElem& One : All.SphereElems)
	{
		if (!Meets(One)) continue;
		const FKSphereElem Ball = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Sphere"), TEXT("radius = ") + Number(Ball.Radius), Ball.Center, FQuat::Identity, false, FVector(Ball.Radius, 0, 0), One.Center);
	}
	for (const FKSphylElem& One : All.SphylElems)
	{
		if (!Meets(One)) continue;
		// Box3D's stands along its y
		const FKSphylElem Pill = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Capsule"), FString::Printf(TEXT("radius = %s, height = %s"), *Number(Pill.Radius), *Number(Pill.Length + 2 * Pill.Radius)), Pill.Center,
			Pill.Rotation.Quaternion() * FQuat(FVector(1, 0, 0), UE_HALF_PI), true, FVector(Pill.Radius, Pill.Length + 2 * Pill.Radius, 0), One.Center);
	}
	for (const FKConvexElem& One : All.ConvexElems)
	{
		if (!Meets(One)) continue;
		FString Points;
		for (const FVector& Point : One.VertexData)
		{
			Points += (Points.IsEmpty() ? TEXT("") : TEXT(", ")) + Vector(One.GetTransform().TransformPosition(Point) * Scale);
		}
		Add(TEXT("HullCollider"), TEXT("vertices = [") + Points + TEXT("]"), FVector::ZeroVector, FQuat::Identity, true, FVector::ZeroVector, FVector::ZeroVector);
	}
	if (!All.GetElementCount())
	{
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(From);
		if (Mesh && Mesh->GetStaticMesh())
		{
			Passes(From, FString::Printf(TEXT("its mesh, %s, has no simple collision. Add one in the Static Mesh Editor (Collision > Add Box Simplified Collision), or set its Collision Preset to NoCollision"),
				*Mesh->GetStaticMesh()->GetName()));
		}
	}
}

// The first of each kind on the entity itself, where one filter does for them, and the rest for Parts, with every one that
// goes with a bone
void FPurrBodies::Put(const TArray<FShape>& Shapes, TArray<FString>& Out)
{
	if (Shapes.IsEmpty())
	{
		return;
	}
	// A mesh the match's code gives the body is on its entity (SetMesh), and stays as it is when a component beside it is off
	const FShape* First = Shapes.FindByPredicate([this](const FShape& Shape) { return Shape.Rides.IsEmpty() && !(bShaped && Shape.bNamed); });
	if (const FShape* Pill = bWalks ? Shapes.FindByPredicate([](const FShape& Shape) { return Shape.Rides.IsEmpty() && !FCString::Strcmp(Shape.Kind, TEXT("Capsule")); }) : nullptr)
	{
		First = Pill; // What a character walks by is its entity's (UnrealMoveCapsule)
	}
	auto BesideOf = [this](const FShape& Shape) { return Both(Shape.Beside, bKinds && Shape.Asks ? TArray<FString>{ AsksOf(Shape.Asks) } : TArray<FString>()); };
	TSet<FString> Has;
	FString Rest, Kept;
	int32 Count = 0;
	for (const FShape& Shape : Shapes)
	{
		const FString Text = FString::Printf(TEXT("Box3D.%s { %s }"), Shape.Kind, *Shape.Fields);
		const TArray<FString> Beside = BesideOf(Shape);
		if (First && Shape.Rides.IsEmpty() && Shape.Filter() == First->Filter() && Beside == BesideOf(*First) && !Has.Contains(Shape.Kind))
		{
			Has.Add(Shape.Kind);
			Out.Add(Text);
			continue;
		}
		FString Which;
		if (bOpen || Shape.bNamed) // Kept, so that each may answer otherwise from now on, or be off
		{
			Which = FString::Printf(TEXT("Entity part%d = "), Count);
			Kept += FString::Printf(TEXT(" its.all.Add(part%d);"), Count++);
		}
		Rest += FString::Printf(TEXT("        %sSpawn(Box3D.Part { of = this }, %s, %s%s%s);\n"), *Which, *Text, *Shape.Filter(), *(Beside.IsEmpty() ? FString() : TEXT(", ") + FString::Join(Beside, TEXT(", "))),
			*(Shape.Rides.IsEmpty() ? Follows : TEXT(", ") + Shape.Rides)); // On a bone it goes by that, which goes by its Actor's (animator.inc)
	}
	if (First)
	{
		Out.Add(First->Filter());
		Out.Append(BesideOf(*First)); // Each apart, as a prefab has a `;` after each
	}
	if (!Kept.IsEmpty())
	{
		Rest += TEXT("        world.Edit<UnrealShapes>(this, its) {") + Kept + TEXT(" }\n");
		Out.Add(TEXT("UnrealShapes"));
	}
	if (!Rest.IsEmpty())
	{
		int32& Which = MoreIndex.FindOrAdd(Rest, INDEX_NONE);
		if (Which == INDEX_NONE)
		{
			Which = More.Add(MoveTemp(Rest));
		}
		(bMaking && bScales ? Spawned : InLevel).Add(Which);
		Out.Add(FString::Printf(TEXT("PurrParts { Which = %d }"), Which));
	}
}

// Its wheels, in the order of their names. Category: what their body is, to what they stand on
void FPurrBodies::Roll(const AActor* Actor, bool bBody, int64 Category, TArray<FChild>& Out)
{
	TInlineComponentArray<UPurrWheelComponent*> Wheels(Actor);
	Wheels.Sort([](const UPurrWheelComponent& A, const UPurrWheelComponent& B) { return A.GetFName().LexicalLess(B.GetFName()); });
	if (Wheels.Num() && !Actor->FindComponentByClass<UPurrBodyComponent>())
	{
		UE_LOG(LogPurr, Error, TEXT("%s has a Purr Wheel, %s, and no Purr Body, so its wheels hold nothing up. Add a Purr Body to the Actor, beside its wheels."), *Actor->GetActorNameOrLabel(), *Wheels[0]->GetName());
	}
	const UPurrCarComponent* Car = Actor->FindComponentByClass<UPurrCarComponent>();
	if (Car && Wheels.IsEmpty())
	{
		UE_LOG(LogPurr, Error, TEXT("%s has a Purr Car, %s, and no Purr Wheel, so it has nothing to drive. Add a Purr Wheel to the Actor for each of its wheels, and a Purr Body."), *Actor->GetActorNameOrLabel(), *Car->GetName());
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
		FChild One;
		One.Is = Wheel;
		One.Name = FString::Printf(TEXT("PurrWheel%d"), Out.Num());
		// Box3D's wheel has its suspension along its y and rolls along its z: the Actor's z and x
		One.Text = FString::Printf(TEXT("entity %s { Box3D.Part { of = this.root }; Box3D.Wheel { center = %s, rotation = quaternion(0.5, 0.5, 0.5, 0.5), radius = %s, mass = %s, dampingRate = %s, suspensionDistance = %s, "),
			*One.Name, *Vector(FVector(Is.Center)), *Number(Is.Radius), *Number(Is.Mass), *Number(Is.DampingRate), *Number(Is.SuspensionDistance))
			+ FString::Printf(TEXT("forceAppPointDistance = %s, spring = %s, damper = %s, targetPosition = %s, forwardFriction = %s, sidewaysFriction = %s, "), *Number(Is.ForceHeight), *Number(Is.Spring),
			*Number(Is.Damper), *Number(Is.TargetPosition), *Friction(Is.ForwardFriction), *Friction(Is.SidewaysFriction))
			// 5 m a second, as Unity's has it: below it a wheel takes smaller steps
			+ FString::Printf(TEXT("substepSpeed = 500, category = %lld, mask = %lld, enabled = %s, expansionLimited = %s }; "), Category, Is.Mask, Said(Is.bEnabled), Said(Is.bExpansionLimited))
			+ FString::Printf(TEXT("UPurrWheelComponent { Which = %llu, Turn = %s, Scale = %s, Size = %s }; }"), Purr::ComponentKey(*Wheel), *Turn(FQuat(Is.Turn)), *Number(Is.Scale), *Vector(FVector(Is.Size)));
		Out.Add(One);
	}
}

bool FPurrBodies::IsOf(const AActor* Actor, const TSet<FString>& Classes)
{
	const auto Gives = [&Classes](const UClass* Class)
	{
		for (; Class; Class = Class->GetSuperClass())
		{
			if (Classes.Contains(Purr::CodeName(*Class)))
			{
				return true;
			}
		}
		return false;
	};
	return Gives(Actor->GetClass()) || Actor->GetComponents().Array().ContainsByPredicate([&Gives](const UActorComponent* One) { return One && Gives(One->GetClass()); });
}

// The axis a body held to a plane doesn't move along, INDEX_NONE for one that isn't
static int32 AcrossPlane(EPurrPlane Plane)
{
	switch (Plane == EPurrPlane::Project ? FBodyInstance::ResolveDOFMode(EDOFMode::Default) : EDOFMode::None)
	{
	case EDOFMode::YZPlane: return 0;
	case EDOFMode::XZPlane: return 1;
	case EDOFMode::XYPlane: return 2;
	default: return Plane == EPurrPlane::YZPlane ? 0 : Plane == EPurrPlane::XZPlane ? 1 : Plane == EPurrPlane::XYPlane ? 2 : INDEX_NONE;
	}
}

TArray<FString> FPurrBodies::Of(const AActor* Actor, TArray<FChild>& Children)
{
	Children.Reset();
	bMaking = Actor == Sample.Get();
	bOpen = !Changed.IsEmpty() && IsOf(Actor, Changed);
	const UPurrBodyComponent* Is = Actor->FindComponentByClass<UPurrBodyComponent>();
	bStill = Stands(Actor);
	bPassed = false;
	bShaped = IsOf(Actor, Meshes);
	bWalks = Actor->FindComponentByClass<UPurrCharacterMovement>() != nullptr;
	const FTransform In(Actor->GetActorQuat(), Actor->GetActorLocation());
	TArray<FShape> Found;
	struct FOwn
	{
		const UPrimitiveComponent* Is;
		int32 First, Count;
	};
	TArray<FOwn> Each; // Which of Found are whose
	TInlineComponentArray<UPrimitiveComponent*> Components(Actor);
	for (const UPrimitiveComponent* One : Components)
	{
		if (!WheelOver(One)) // A wheel meets the ground by itself: what goes up and down with it is only seen
		{
			const int32 Had = Found.Num();
			Shapes(One, One->GetComponentTransform(), In, Found, false);
			Each.Add({ One, Had, Found.Num() - Had });
			const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(One);
			if (Named.Contains(One) && !Carried.Contains(One) && Found.Num() == Had && !(Mesh && Mesh->GetStaticMesh())) // Which Shapes said of a mesh
			{
				UE_LOG(LogPurr, Warning, TEXT("Simulated code names the collision of %s's %s, to turn it off and on or to size it, and it has no shape for anything to meet, so that changes nothing. %s"), *Actor->GetActorNameOrLabel(), *One->GetName(),
					One->IsA<USkeletalMeshComponent>() ? TEXT("Give its Skeletal Mesh a Physics Asset with a body on each bone that is to be met.") : Mesh ? TEXT("Give it a Static Mesh with simple collision.") : TEXT("Name a Box, Sphere or Capsule Collision, or a mesh with simple collision."));
			}
		}
	}
	bStill = false;
	bWalked |= bWalks;
	const bool bListens = bTouches && IsOf(Actor, Hears);
	for (const FOwn& One : Each)
	{
		const TConstArrayView<FShape> Its = MakeArrayView(Found).Slice(One.First, One.Count);
		LookAt(One.Is, Is, Its);
		Listen(One.Is, Its, Found, bListens);
	}
	TArray<FString> Out;
	const bool bBody = Is || Found.Num() || Actor->FindComponentByClass<UPurrCharacterMovement>();
	const FShape* First = Found.FindByPredicate([](const FShape& Shape) { return Shape.Rides.IsEmpty(); });
	Placed(Actor, true, Children);
	Roll(Actor, bBody, First ? First->Category & MAX_uint32 : int64(1) << ECC_WorldDynamic, Children);
	if (bConstraints)
	{
		PurrJoints::Hold(Actor, bMaking, Children, Ignored);
	}
	if (!bBody)
	{
		return Out;
	}
	if (Found.IsEmpty() && !bPassed && !IsOf(Actor, Meshes))
	{
		UE_LOG(LogPurr, Warning, TEXT("%s has a Purr Body and no collision, so it meets nothing. Add a Box, Sphere or Capsule Collision, or a Static Mesh with simple collision, and set its Collision Preset to one that blocks. For a shape made in the match, call its Purr Body's Set Mesh."), *Actor->GetActorNameOrLabel());
	}
	if (Actor->FindComponentByClass<UPurrCharacterMovement>() && !Found.ContainsByPredicate([](const FShape& Shape) { return !FCString::Strcmp(Shape.Kind, TEXT("Capsule")); }))
	{
		UE_LOG(LogPurr, Warning, TEXT("%s has a Purr Character Movement and no capsule, so it walks through everything. Make its root a Capsule Collision, with the Collision Preset Pawn."), *Actor->GetActorNameOrLabel());
	}
	const USceneComponent* Root = Actor->GetRootComponent();
	const bool bDynamic = Simulates(Actor);
	if (Is && Is->Type == EPurrBodyType::Dynamic && !bDynamic)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s's Purr Character Movement moves it, so its Purr Body is taken for a Kinematic one. Set the Purr Body's Type to Kinematic."), *Actor->GetActorNameOrLabel());
	}
	if (Is && Is->bRewind && !bRewinds && GetDefault<UPurrSettings>()->MaxRewind <= 0)
	{
		UE_LOG(LogPurr, Warning, TEXT("%s's Purr Body has Rewind ticked, and the match keeps no past. Set Project Settings > Plugins > PurrNet Cheetah > Max Rewind to the seconds a shot may look back, like 0.5."), *Actor->GetActorNameOrLabel());
	}
	bRewinds |= Is && Is->bRewind;
	// One with a mesh's triangles is put where code moves it, and carries nothing there
	const bool bPut = Found.ContainsByPredicate([](const FShape& Shape) { return !FCString::Strcmp(Shape.Kind, TEXT("MeshCollider")); });
	FString Body = FString::Printf(TEXT("Box3D.Body { type = Box3D.BodyType.%s"), bDynamic ? TEXT("Dynamic") : !bPut && (Is || !Root || Root->Mobility == EComponentMobility::Movable) ? TEXT("Kinematic") : TEXT("Static"));
	if (Is)
	{
		Body += FString::Printf(TEXT(", mass = %s, gravityScale = %s, linearDamping = %s, angularDamping = %s, bullet = %s"), *Number(Is->Mass), *Number(Is->GravityScale), *Number(Is->LinearDamping),
			*Number(Is->AngularDamping), Said(Is->bUseCCD)) + (Is->bRewind ? TEXT(", rewind = true") : TEXT(""))
			+ (bDynamic && !Is->bStartAwake ? TEXT(", asleep = true") : TEXT(""))
			+ (Is->bOverrideMaxAngularVelocity ? TEXT(", maxAngularVelocity = ") + Number(FMath::DegreesToRadians(FMath::Abs(Is->MaxAngularVelocity))) : FString());
	}
	Out.Add(Body + TEXT(" }"));
	Out.Add(TEXT("Box3D.Target"));
	const bool bCenters = bDynamic && (!Is->CenterOfMassOffset.IsZero() || IsOf(Actor, Centers));
	if (bCenters)
	{
		Out.Add(FString::Printf(TEXT("UnrealCentered { by = %s }"), *Vector(Is->CenterOfMassOffset)));
	}
	bCentered |= bCenters;
	if (Is && Is->GravityScale != 0 && Is->GravityScale != 1 && IsOf(Actor, Floats)) // Pulled again, it's as hard as before
	{
		Out.Add(FString::Printf(TEXT("UnrealGravity { scale = %s }"), *Number(Is->GravityScale)));
	}
	const int32 Across = bDynamic ? AcrossPlane(Is->Plane) : INDEX_NONE;
	if (Is && (Across != INDEX_NONE || Is->bLockXTranslation || Is->bLockYTranslation || Is->bLockZTranslation || Is->bLockXRotation || Is->bLockYRotation || Is->bLockZRotation))
	{
		const bool bIn = Across != INDEX_NONE; // It turns about what stands on its plane alone
		Out.Add(FString::Printf(TEXT("Box3D.BodySettings { sleepSpeed = 5, lockPositionX = %s, lockPositionY = %s, lockPositionZ = %s, lockRotationX = %s, lockRotationY = %s, lockRotationZ = %s }"),
			Said(Is->bLockXTranslation || Across == 0), Said(Is->bLockYTranslation || Across == 1), Said(Is->bLockZTranslation || Across == 2),
			Said(Is->bLockXRotation || (bIn && Across != 0)), Said(Is->bLockYRotation || (bIn && Across != 1)), Said(Is->bLockZRotation || (bIn && Across != 2))));
	}
	if (bResizes)
	{
		const FString Scale = Vector(Actor->GetActorScale3D());
		Out.Add(FString::Printf(TEXT("Box3D.FollowsScale { scale = %s, unreal = true }"), *Scale));
		Follows = FString::Printf(TEXT(", Box3D.FollowsScale { scale = %s, of = this, unreal = true }"), *Scale);
	}
	Put(Found, Out);
	Follows.Empty();
	// Its ground made in the match (SetMesh) stops everything until code says otherwise, where no shape of its own is beside it
	const bool bApart = bShaped && !bWalks && First && !Found.ContainsByPredicate([](const FShape& Shape) { return Shape.Rides.IsEmpty() && !Shape.bNamed; });
	if ((bOpen && !First) || bApart)
	{
		Out.Add(FString::Printf(TEXT("Box3D.CollisionFilter { category = %lld, mask = %lld }"), First ? First->Category & MAX_uint32 : int64(1) << ECC_WorldStatic, ((int64(1) << Channels) - 1) | Asked));
	}
	bOpen = false;
	return Out;
}

void FPurrBodies::LookAt(const UPrimitiveComponent* One, const UPurrBodyComponent* Body, TConstArrayView<FShape> Found)
{
	const ECollisionEnabled::Type Works = One->GetCollisionEnabled();
	const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(One);
	const bool bAsksSkin = Skin && Skin->bEnablePerPolyCollision && Works != ECollisionEnabled::NoCollision;
	if (Found.IsEmpty() && Works != ECollisionEnabled::ProbeOnly && !bAsksSkin)
	{
		return;
	}
	TArray<FPurrIgnored::FOne>& Out = Reading ? Reading->Ignored : Ignored;
	FPurrIgnored::OfShape(*One, Body, bWalks && !Reading, Reading != nullptr, bMaking && !Reading, Out);
	TArray<const UBodySetup*> Setups;
	if (!Skin)
	{
		Setups.Add(const_cast<UPrimitiveComponent*>(One)->GetBodySetup());
	}
	else if (const UPhysicsAsset* Asset = Skin->GetPhysicsAsset())
	{
		Setups.Append(Asset->SkeletalBodySetups);
	}
	if (One->IsA<UStaticMeshComponent>())
	{
		FPurrIgnored::OfMesh(Setups[0], Found.ContainsByPredicate([](const FShape& Shape) { return !FCString::Strcmp(Shape.Kind, TEXT("MeshCollider")); }), Out);
	}
	if (Found.ContainsByPredicate([](const FShape& Shape) { return !Shape.IsSensor(); }))
	{
		const bool bFalls = Body && Body->Type == EPurrBodyType::Dynamic && !bWalks;
		for (const UBodySetup* Setup : Setups)
		{
			FPurrIgnored::OfMaterial(FBodyInstance::GetSimplePhysicalMaterial(&One->BodyInstance, const_cast<UPrimitiveComponent*>(One), const_cast<UBodySetup*>(Setup)), bFalls, bFalls && Body->Mass <= 0, Out);
		}
	}
}

// Unreal tells two of each other where both have Generate Overlap Events on, which a mesh of a skeleton doesn't as it's made,
// nor a Static Mesh Actor's
void FPurrBodies::Listen(const UPrimitiveComponent* One, TConstArrayView<FShape> Found, TConstArrayView<FShape> All, bool bListens)
{
	if (!bTouches)
	{
		return;
	}
	for (const FShape& Shape : Found)
	{
		if (Shape.IsSensor() && !Shape.bUnheard)
		{
			Ears.AddUnique({ Shape.Category & MAX_uint32, Shape.Mask & Objects(), bListens });
		}
	}
	if (One->GetGenerateOverlapEvents() || !CollisionEnabledHasQuery(One->GetCollisionEnabled()))
	{
		return;
	}
	const bool bOfClass = bMaking || !CastChecked<UPrimitiveComponent>(One->GetArchetype())->GetGenerateOverlapEvents();
	const int64 Blocks = Answers(One, ECR_Block), Overlaps = Answers(One, ECR_Overlap) & Objects();
	const bool bStops = CollisionEnabledHasPhysics(One->GetCollisionEnabled()) && (Blocks & Objects());
	if (const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(One))
	{
		// (One whose capsule is heard has its hit bones for shots)
		if (Skin->GetPhysicsAsset() && !All.ContainsByPredicate([](const FShape& Shape) { return !Shape.bUnheard; }))
		{
			Deaf.Add({ { int64(1) << One->GetCollisionObjectType(), (Blocks & Objects()) | Overlaps, bListens },
				{ FPurrIgnored::NameOf(*One, bOfClass), {}, TEXT("Generate Overlap Events off, so no trigger hears its hit bones. Turn it on.") } });
		}
	}
	// A trigger whose own code listens. One that stops a trace beside others may be there for that
	else if (bListens && Overlaps && !bStops && (!(Blocks & ~Objects()) || Found.Num() == All.Num()))
	{
		Ignored.Add({ FPurrIgnored::NameOf(*One, bOfClass), {}, TEXT("Generate Overlap Events off, so it hears nothing. Turn it on.") });
	}
}

void FPurrBodies::SayIgnored(TArray<FPurrSaid>& Out) const
{
	TArray<FPurrIgnored::FOne> Its = Ignored;
	for (const FDeaf& One : Deaf)
	{
		if (Ears.ContainsByPredicate([&One](const FEar& Ear) { return (Ear.bListens || One.Is.bListens) && (Ear.Sees & One.Is.Kind) && (One.Is.Sees & Ear.Kind); }))
		{
			Its.Add(One.Says);
		}
	}
	FPurrIgnored::Say(Its, bWalked, Out);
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
	return One;
}

TMap<FName, FPurrBodies::FScenery> FPurrBodies::Known;
TMap<FString, TArray<uint8>> FPurrBodies::KnownFiles;

bool FPurrBodies::Knows(FName Package)
{
	return Known.Contains(Package);
}

void FPurrBodies::Forget(const TSet<FName>& Packages)
{
	// How a component answers the project's channels is its preset's, read as it loads
	static uint32 Presets = 0;
	uint32 Now = GetTypeHash(Objects());
	for (int32 i = 0; i < UCollisionProfile::Get()->GetNumOfProfiles(); i++)
	{
		const FCollisionResponseTemplate* One = UCollisionProfile::Get()->GetProfileByIndex(i);
		Now = HashCombine(HashCombine(Now, GetTypeHash(One->Name)), HashCombine(GetTypeHash(int32(One->ObjectType) << 8 | int32(One->CollisionEnabled)),
			FCrc::MemCrc32(One->ResponseToChannels.EnumArray, sizeof One->ResponseToChannels.EnumArray)));
	}
	if (Now != Presets)
	{
		Presets = Now;
		Known.Reset();
	}
	else if (Packages.IsEmpty())
	{
		return;
	}
	TSet<FString> Used;
	for (auto It = Known.CreateIterator(); It; ++It)
	{
		if (Packages.Contains(It->Key) || Packages.Intersect(It->Value.From).Num())
		{
			It.RemoveCurrent();
		}
		else
		{
			Used.Append(It->Value.Uses);
		}
	}
	for (auto It = KnownFiles.CreateIterator(); It; ++It)
	{
		if (!Used.Contains(It->Key))
		{
			It.RemoveCurrent();
		}
	}
}

void FPurrBodies::Warn(const FString& What) const
{
	if (Reading)
	{
		Reading->Said.Add(What);
	}
	else
	{
		UE_LOG(LogPurr, Warning, TEXT("%s"), *What);
	}
}

void FPurrBodies::Passes(const UPrimitiveComponent* From, const FString& Why, bool bError) const
{
	if (Notes)
	{
		Notes->Add(TEXT("the match passes through it: ") + Why);
		return;
	}
	const FString Said = FString::Printf(TEXT("The match passes through %s's %s: %s."), *From->GetOwner()->GetActorNameOrLabel(), *From->GetName(), *Why);
	if (!bError)
	{
		Warn(Said);
		return;
	}
	UE_LOG(LogPurr, Error, TEXT("%s"), *Said);
	if (Reading)
	{
		Reading->bWhole = false; // To say it again
	}
}

bool FPurrBodies::Takes(const UPrimitiveComponent* Part, bool bScenery, TArray<FString>& Left)
{
	if (bScenery ? !IsMet(Part) : WheelOver(Part) != nullptr)
	{
		return false;
	}
	if (Part->IsA<ULandscapeHeightfieldCollisionComponent>())
	{
		return true;
	}
	FPurrBodies Its;
	Its.Notes = &Left;
	Its.bStill = !bScenery && Stands(Part->GetOwner());
	TArray<FShape> Found;
	const FTransform& At = Part->GetComponentTransform();
	Its.Shapes(Part, At, FTransform(At.GetRotation(), At.GetLocation()), Found, bScenery);
	return Found.Num() > 0;
}

void FPurrBodies::Read(AActor* Actor, FScenery& Out)
{
	const TGuardValue<FScenery*> Its(Reading, &Out);
	auto From = [&Out](const UObject* What)
	{
		for (; What; What = Cast<UClass>(What) ? Cast<UClass>(What)->GetSuperClass() : nullptr) // A Blueprint's parents too
		{
			if (!What->GetPackage()->HasAnyPackageFlags(PKG_CompiledIn))
			{
				Out.From.Add(What->GetPackage()->GetFName());
			}
		}
	};
	// An Actor's own Data Layers are asked about whether or not it's loaded
	const bool bBegins = FPurrWhole::Begins(*Actor);
	Out.bWhole &= !Actor->IsA<ASimulatedActor>() && !Own.Contains(Actor) && !Actor->FindComponentByClass<UPhysicsConstraintComponent>() && bBegins && (!FPurrWhole::InstanceOf(*Actor) || Actor->GetDataLayerAssets().IsEmpty());
	if (FName Level = FPurrWhole::LevelOf(*Actor); !Level.IsNone())
	{
		Out.From.Add(Level);
	}
	From(Actor->GetClass());
	const AActor* Top = Actor;
	while (Top && !Top->IsA<ASimulatedActor>())
	{
		Top = Top->GetAttachParentActor();
	}
	if (Top || Own.Contains(Actor) || Actor->IsA<APawn>() || Actor->IsEditorOnly() || !bBegins)
	{
		return;
	}
	TInlineComponentArray<UPrimitiveComponent*> Components(Actor);
	for (const UPrimitiveComponent* One : Components)
	{
		if (!IsMet(One))
		{
			continue;
		}
		From(One->GetClass());
		if (const ULandscapeHeightfieldCollisionComponent* Land = Cast<ULandscapeHeightfieldCollisionComponent>(One))
		{
			const ALandscapeProxy* Proxy = Land->GetLandscapeProxy();
			const UPhysicalMaterial* Is = Proxy && Proxy->DefaultPhysMaterial ? ToRawPtr(Proxy->DefaultPhysMaterial) : ToRawPtr(GEngine->DefaultPhysMaterial);
			From(Is);
			for (const ULandscapeLayerInfoObject* Layer : Land->ComponentLayerInfos)
			{
				From(Layer);
			}
			FPurrIgnored::OfMaterial(Is, false, false, Out.Ignored);
			FPurrIgnored::OfGround(*Land, Out.Ignored);
			FPurrGroundPart Part;
			FString Said;
			if (FPurrGroundPart::Read(Land, FString::Printf(TEXT("friction = %s, bounce = %s }, Box3D.CollisionFilter { category = %lld, mask = %lld }%s"), *Number(Is ? Is->Friction : 0.7),
				*Number(Is ? Is->Restitution : 0.3), int64(1) << Land->GetCollisionObjectType(), MaskOf(Land, Works(Land)),
				*FString::Join(Both(Both({ FString() }, MixingOf(Is)), Kinds(Land, Works(Land)) ? TArray<FString>{ AsksOf(Kinds(Land, Works(Land))) } : TArray<FString>()), TEXT(", "))), Part, Said))
			{
				Out.Grounds.Add(MoveTemp(Part));
			}
			else
			{
				Warn(Said);
			}
			continue;
		}
		UBodySetup* Setup = const_cast<UPrimitiveComponent*>(One)->GetBodySetup();
		From(Setup);
		From(FBodyInstance::GetSimplePhysicalMaterial(&One->BodyInstance, const_cast<UPrimitiveComponent*>(One), Setup));
		for (int32 i = 0; i < One->GetNumMaterials(); i++) // Whose physical material may be another one day
		{
			From(One->GetMaterial(i));
		}
		if (const USkeletalMeshComponent* Skin = Cast<USkeletalMeshComponent>(One))
		{
			From(Skin->GetSkeletalMeshAsset());
			From(Skin->GetPhysicsAsset());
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
			FScenery::FBody Body = { One->GetPathName(), Actor->GetActorNameOrLabel() + TEXT("/") + One->GetName(), FTransform(Place.GetRotation(), Place.GetLocation()) };
			Shapes(One, Place, Body.At, Body.Shapes, true);
			if (&Place == &Places[0])
			{
				LookAt(One, nullptr, Body.Shapes);
			}
			if (Body.Shapes.Num())
			{
				Out.Bodies.Add(MoveTemp(Body));
			}
		}
	}
}

FString FPurrBodies::Scenery(UWorld* Level, const FPurrWhole& Whole)
{
	FScenery Here;
	TMap<FName, FScenery> Fresh; // Of the Actors loaded for this
	for (TActorIterator<AActor> Actor(Level); Actor; ++Actor)
	{
		const FName Package = Whole.LoadedFor(**Actor);
		Read(*Actor, Package.IsNone() ? Here : Fresh.FindOrAdd(Package));
	}
	TArray<const FScenery*> All = { &Here };
	for (const TPair<FName, FScenery>& One : Fresh)
	{
		All.Add(&One.Value);
	}
	for (const FName Package : Whole.Left)
	{
		if (const FScenery* One = Known.Find(Package))
		{
			All.Add(One);
			for (const FString& File : One->Uses)
			{
				Files.FindOrAdd(File, KnownFiles[File]);
			}
		}
	}
	TArray<const FScenery::FBody*> Stand;
	TArray<const FPurrGroundPart*> Grounds;
	for (const FScenery* One : All)
	{
		for (const FScenery::FBody& Body : One->Bodies)
		{
			Stand.Add(&Body);
		}
		for (const FPurrGroundPart& Part : One->Grounds)
		{
			Grounds.Add(&Part);
		}
		for (const FString& What : One->Said)
		{
			UE_LOG(LogPurr, Warning, TEXT("%s"), *What);
		}
		Ignored.Append(One->Ignored);
	}
	// The same level is the same text
	Stand.StableSort([](const FScenery::FBody& A, const FScenery::FBody& B) { return A.Path < B.Path; });
	Grounds.StableSort([](const FPurrGroundPart& A, const FPurrGroundPart& B) { return A.Path < B.Path; });
	FString Out;
	for (FPurrGround& Ground : FPurrGround::Of(Grounds))
	{
		Out += FString::Printf(TEXT("    Spawn(Box3D.Body { type = Box3D.BodyType.Static, position = %s, rotation = %s }, Box3D.HeightFieldCollider { baked = %s, minimumHeight = %s, maximumHeight = %s, %s);\n"),
			*Vector(Ground.Place.GetLocation()), *Turn(Ground.Place.GetRotation()), *Asset(TEXT("UnrealTerrain"), TEXT(".terrain"), MoveTemp(Ground.Data)), *Number(Ground.Low), *Number(Ground.High),
			*(bKinds || !Ground.Has.Contains(TEXT(", UnrealAsks")) ? Ground.Has : Ground.Has.Left(Ground.Has.Find(TEXT(", UnrealAsks")))));
	}
	for (const FScenery::FBody* Body : Stand)
	{
		TArray<FString> Has = { FString::Printf(TEXT("Box3D.Body { type = Box3D.BodyType.Static, position = %s, rotation = %s }"), *Vector(Body->At.GetLocation()), *Turn(Body->At.GetRotation())) };
		Put(Body->Shapes, Has);
		Out += TEXT("    Spawn(") + FString::Join(Has, TEXT(", ")) + TEXT("); // ") + Body->Name + TEXT("\n"); // Whose it is, for what purr says of its shapes
	}
	for (TPair<FName, FScenery>& One : Fresh)
	{
		if (One.Value.bWhole)
		{
			for (const FString& File : One.Value.Uses)
			{
				KnownFiles.FindOrAdd(File, Files[File]);
			}
			Known.Add(One.Key, MoveTemp(One.Value));
		}
	}
	return Out;
}

FString FPurrBodies::Parts() const
{
	// A class spawned at a scale has its shapes sized by it (box3d.purr, MadeAt), its parts' too
	auto Handler = [this](const TSet<int32>& Its, const TCHAR* Name, const TCHAR* And, const TCHAR* With)
	{
		FString Out;
		bool bKeeps = false;
		for (int32 i = 0; i < More.Num(); i++)
		{
			if (Its.Contains(i))
			{
				bKeeps |= More[i].Contains(TEXT("UnrealShapes"));
				Out += FString::Printf(TEXT("    if (parts.Which == %d)\n    {\n%s    }\n"), i, *More[i].Replace(TEXT(");\n"), With));
			}
		}
		return Out.IsEmpty() ? Out : FString::Printf(TEXT("event(EarlySpawned) %s(PurrParts parts%s%s)\n{\n"), Name, bKeeps ? TEXT(", mut World world") : TEXT(""), And) + Out + TEXT("}\n");
	};
	return More.IsEmpty() ? FString() : TEXT("component PurrParts { int Which; }\n")
		+ Handler(InLevel, TEXT("PurrAddParts"), bScales ? TEXT(", without Box3D.MadeAt") : TEXT(""), TEXT(");\n"))
		+ Handler(Spawned, TEXT("PurrAddMadeParts"), TEXT(", Box3D.MadeAt made, Transform at"), TEXT(", made, Transform { localScale = at.localScale });\n"));
}
