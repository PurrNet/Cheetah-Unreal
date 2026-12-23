#include "PurrBodies.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "AnimationRuntime.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "LandscapeComponent.h"
#include "LandscapeDataAccess.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeProxy.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PhysicsEngine/SkeletalBodySetup.h"
#include "PreviewScene.h"
#include "PurrAnimBake.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "PurrSettings.h"
#include "PurrText.h"
#include "PurrWheel.h"
#include "Simulated.h"

using namespace PurrText;

namespace
{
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

	void Say(TArray<uint8>& Out, const void* What, int32 Size)
	{
		Out.Append(static_cast<const uint8*>(What), Size);
	}

	// A Landscape's collision, a component of it at a time, as a height field: the heights its own component has at each
	// point of its collision's grid (every `CollisionScale`th of the component's). Box3D's field stands along its y, so
	// the body is turned for Unreal's z, its rows going along the component's -y from its far edge. Empty where the
	// component has no Landscape, or its heights aren't loaded. `File`: what names one of its bytes.
	FString Ground(const ULandscapeHeightfieldCollisionComponent* Land, TFunctionRef<FString(const TCHAR*, TArray<uint8>&&, const TCHAR*)> File)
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
		// As Unity's export writes a terrain (notes/unity/terrain-export.md), but saying its squares are cut Unreal's way (2)
		double Low = Heights[0], High = Heights[0];
		TArray<uint8> Bytes, Holes;
		if (Found.Contains(false))
		{
			for (int32 Row = 0; Row < Quads; Row++)
			{
				for (int32 Column = 0; Column < Quads; Column++)
				{
					const int32 At = Column + Row * Side;
					Holes.Add(!Found[At] || !Found[At + 1] || !Found[At + Side] || !Found[At + Side + 1]);
				}
			}
		}
		Say(Bytes, "PURRTERR", 8);
		const uint32 Head[4] = { 2, uint32(Side), uint32(Side), uint32(Holes.Num()) };
		const float Grid[3] = { 1, 1, 1 };
		Say(Bytes, Head, sizeof Head);
		Say(Bytes, Grid, sizeof Grid);
		for (const double Height : Heights)
		{
			Low = FMath::Min(Low, Height);
			High = FMath::Max(High, Height);
			const float Is = float(Height);
			Say(Bytes, &Is, sizeof Is);
		}
		Bytes.Append(Holes);
		const FString Name = File(TEXT("UnrealTerrain"), MoveTemp(Bytes), TEXT("terrain"));
		const UPhysicalMaterial* Is = Land->BodyInstance.GetSimplePhysicalMaterial();
		const FQuat Up = Place.GetRotation() * FQuat(FVector(1, 0, 0), UE_HALF_PI);
		return FString::Printf(TEXT("    Spawn(Box3D.Body { type = Box3D.BodyType.Static, position = %s, rotation = %s }, Box3D.HeightFieldCollider { baked = %s, ")
			TEXT("scale = float3(%s, 1, %s), minimumHeight = %s, maximumHeight = %s, friction = %s, bounce = %s }, Box3D.CollisionFilter { category = %lld, mask = %lld });\n"),
			*Vector(Corner), *Turn(Up), *Name, *Number(Step * Scale.X), *Number(Step * Scale.Y), *Number(Low), *Number(High),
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

bool FPurrBodies::Simulates(const AActor* Actor)
{
	const UPurrBodyComponent* Body = Actor->FindComponentByClass<UPurrBodyComponent>();
	return Body && Body->Type == EPurrBodyType::Dynamic && !Actor->FindComponentByClass<UPurrCharacterMovement>();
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

// `At`: where its geometry is. `In`: where the body is, with no scale. `bStatic`: the body is scenery's
void FPurrBodies::Shapes(const UPrimitiveComponent* From, const FTransform& At, const FTransform& In, TArray<FShape>& Out, bool bStatic) const
{
	if (From->GetCollisionEnabled() == ECollisionEnabled::NoCollision || !(bOpen || MaskOf(From)))
	{
		return;
	}
	if (From->GetCollisionObjectType() >= Channels)
	{
		UE_LOG(LogPurr, Error, TEXT("The match passes through %s's %s: its Object Type is past the project's 16th channel of its own, and the match has room for 16. Give it one of the first 16 in Project Settings > Collision."),
			*From->GetOwner()->GetActorNameOrLabel(), *From->GetName());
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
	const int64 Sees = Answers(From, ECR_Overlap) & Objects();
	const bool bSensor = !bOpen && !(Answers(From, ECR_Block) & Objects()), bRides = Bone != INDEX_NONE, bStops = CollisionEnabledHasPhysics(From->GetCollisionEnabled());
	FShape Shape;
	Shape.Category = int64(1) << From->GetCollisionObjectType();
	// One that stops some kinds of object and lets others come into it is two shapes: itself, and a sensor for those. So is
	// each whose answers change (UnrealAnswer), which has both ready
	const bool bTwin = bTouches && !bStatic && !bSensor && (Sees || bOpen) && From->GetGenerateOverlapEvents();
	Shape.Beside = bTwin ? FString::Printf(TEXT("UnrealSees { kinds = %lld }"), Sees) : FString();
	Shape.Category |= bSensor ? Shape.Category << 32 : 0;
	Shape.Mask = MaskOf(From);
	if (bOpen)
	{
		const int64 Blocks = Answers(From, ECR_Block) & (bStops ? -1 : ~Objects()), All = Blocks | Answers(From, ECR_Overlap) << 32;
		Shape.Mask = All ? All | Asked : 0;
		Shape.Beside += bStops ? TEXT("") : Shape.Beside.IsEmpty() ? TEXT("UnrealAsks { }") : TEXT(", UnrealAsks { }");
	}
	const UPhysicalMaterial* Is = FBodyInstance::GetSimplePhysicalMaterial(&From->BodyInstance, const_cast<UPrimitiveComponent*>(From), Setup);
	// Unreal's density is in grams a cubic centimeter, and the match's units are centimeters and kilograms
	const FString Friction = FString::Printf(TEXT("friction = %s, bounce = %s"), *Number(Is ? Is->Friction : 0.7), *Number(Is ? Is->Restitution : 0.3));
	const FString Sensor = FString::Printf(TEXT(", density = 0, %s, sensor = true"), *Friction); // What weighs is what stops
	// One that a pose moves adds no weight: the body would turn otherwise as its arms go up
	const FString Made = bSensor ? Sensor : FString::Printf(TEXT(", density = %s, %s, sensor = false"), *Number(bRides || (bOpen && !bStops) ? 0 : (Is ? Is->Density : 1) * 0.001), *Friction);
	const FTransform Whole = FTransform(At.GetRotation(), At.GetLocation()).GetRelativeTransform(In);
	const FVector Scale = At.GetScale3D(), Actors = bRides ? From->GetOwner()->GetActorScale3D() : FVector::OneVector;
	// Size: what its bone's own scale makes larger
	auto Add = [&](const TCHAR* Kind, const FString& Fields, const FVector& Center, const FQuat& Rotation, bool bTurns, const FVector& Size)
	{
		Shape.Kind = Kind;
		Shape.Rides = !bRides ? FString() : FString::Printf(TEXT("UnrealOnBone { animated = this, bone = %d, scale = %s, center = %s, axis = %s, size = %s, rest = %s }"), Bone, *Vector(Actors), *Vector(Center),
			*Turn(Rotation), *Vector(Size), *Vector(Scale / Actors.ComponentMax(FVector(UE_SMALL_NUMBER))));
		const bool bMoves = bRides && !FCString::Strcmp(Kind, TEXT("HullCollider")); // Cooked once, as it is on its bone
		const FString There = Fields + (bMoves ? TEXT(", moveOffset = ") : TEXT(", offset = ")) + Vector(Whole.TransformPosition(Center))
			+ (bTurns ? (bMoves ? TEXT(", moveRotation = ") : TEXT(", rotation = ")) + Turn(Whole.GetRotation() * Rotation) : FString());
		Shape.Fields = There + Made;
		Out.Add(Shape);
		if (bTwin)
		{
			Out.Add({ Kind, There + Sensor, Shape.Category | Shape.Category << 32, Sees, FString::Printf(TEXT("UnrealTwin { kind = %lld }"), Shape.Category), Shape.Rides });
		}
	};
	// A mesh whose collision is its triangles (Use Complex Collision As Simple): a MeshCollider of them, on scenery only,
	// as Box3D has meshes on static bodies only. Its winding is Unreal's, which is Box3D's (as Unity's is)
	UStaticMesh* Model = Cast<UStaticMeshComponent>(From) ? Cast<UStaticMeshComponent>(From)->GetStaticMesh() : nullptr;
	if (Setup->CollisionTraceFlag == CTF_UseComplexAsSimple && Model)
	{
		const FString Its = !bStatic || bSensor ? FString() : Triangles(Model);
		if (Its.IsEmpty())
		{
			UE_LOG(LogPurr, Warning, TEXT("The match passes through %s: its mesh, %s, collides by its triangles, which the match has %s. Give it simple collision in the Static Mesh Editor (Collision > Add Box Simplified Collision), and set its Collision Complexity to Project Default."),
				*From->GetOwner()->GetActorNameOrLabel(), *Model->GetName(), !bStatic ? TEXT("only for scenery, not a simulated Actor") : bSensor ? TEXT("only for what blocks")
				: TEXT("only up to 1,048,576 points and triangles"));
			return;
		}
		Shape.Kind = TEXT("MeshCollider");
		Shape.Fields = FString::Printf(TEXT("%s, scale = %s, offset = %s, rotation = %s, friction = %s, bounce = %s"), *Its, *Vector(Scale),
			*Vector(Whole.GetLocation()), *Turn(Whole.GetRotation()), *Number(Is ? Is->Friction : 0.7), *Number(Is ? Is->Restitution : 0.3));
		Out.Add(Shape);
		return;
	}
	const FKAggregateGeom& All = Setup->AggGeom;
	const auto Meets = [](const FKShapeElem& One) { return One.GetCollisionEnabled() != ECollisionEnabled::NoCollision; };
	for (const FKBoxElem& One : All.BoxElems)
	{
		if (!Meets(One)) continue;
		const FKBoxElem Box = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Box"), TEXT("size = ") + Vector(FVector(Box.X, Box.Y, Box.Z)), Box.Center, Box.Rotation.Quaternion(), true, FVector(Box.X, Box.Y, Box.Z));
	}
	for (const FKSphereElem& One : All.SphereElems)
	{
		if (!Meets(One)) continue;
		const FKSphereElem Ball = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Sphere"), TEXT("radius = ") + Number(Ball.Radius), Ball.Center, FQuat::Identity, false, FVector(Ball.Radius, 0, 0));
	}
	for (const FKSphylElem& One : All.SphylElems)
	{
		if (!Meets(One)) continue;
		// Box3D's stands along its y
		const FKSphylElem Pill = One.GetFinalScaled(Scale, FTransform::Identity);
		Add(TEXT("Capsule"), FString::Printf(TEXT("radius = %s, height = %s"), *Number(Pill.Radius), *Number(Pill.Length + 2 * Pill.Radius)), Pill.Center,
			Pill.Rotation.Quaternion() * FQuat(FVector(1, 0, 0), UE_HALF_PI), true, FVector(Pill.Radius, Pill.Length + 2 * Pill.Radius, 0));
	}
	for (const FKConvexElem& One : All.ConvexElems)
	{
		if (!Meets(One)) continue;
		FString Points;
		for (const FVector& Point : One.VertexData)
		{
			Points += (Points.IsEmpty() ? TEXT("") : TEXT(", ")) + Vector(One.GetTransform().TransformPosition(Point) * Scale);
		}
		Add(TEXT("HullCollider"), TEXT("vertices = [") + Points + TEXT("]"), FVector::ZeroVector, FQuat::Identity, true, FVector::ZeroVector);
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

FString FPurrBodies::File(const TCHAR* Called, TArray<uint8>&& Bytes, const TCHAR* Kind) const
{
	const FString Name = FString::Printf(TEXT("%s_%s"), Called, *FMD5::HashBytes(Bytes.GetData(), Bytes.Num()));
	Files.Add(FString::Printf(TEXT("meshes/%s.%s"), *Name, Kind), MoveTemp(Bytes));
	return Name;
}

FString FPurrBodies::Triangles(UStaticMesh* Model) const
{
	if (const FString* Had = Meshed.Find(Model))
	{
		return *Had;
	}
	FString& Its = Meshed.Add(Model);
	constexpr int32 MeshMost = 1 << 20; // MESH_MOST (packages/box3d/bridge.c)
	FTriMeshCollisionData Data;
	if (!Model->GetPhysicsTriMeshData(&Data, false) || Data.Vertices.Num() < 3 || Data.Vertices.Num() > MeshMost || Data.Indices.IsEmpty() || Data.Indices.Num() > MeshMost)
	{
		return Its;
	}
	const int32 Turned = Data.bFlipNormals ? 1 : 0;
	// A big one is a file, as Unity's export writes one (notes/unity/mesh-export.md), once for every place that names it
	if (Data.Vertices.Num() * 12 + Data.Indices.Num() * 12 >= 4096) // As the compiler has it (KEPT_LEAST)
	{
		TArray<uint8> Bytes;
		Bytes.Reserve(24 + 12 * Data.Vertices.Num() + 12 * Data.Indices.Num());
		Say(Bytes, "PURRMESH", 8);
		const uint32 Head[4] = { 1, uint32(Data.Vertices.Num()), uint32(Data.Indices.Num()) * 3, 0 };
		Say(Bytes, Head, sizeof Head);
		for (const FVector3f& Point : Data.Vertices)
		{
			const float Is[3] = { Point.X, Point.Y, Point.Z };
			Say(Bytes, Is, sizeof Is);
		}
		for (const FTriIndices& Three : Data.Indices)
		{
			const int32 Is[3] = { Three.v0, Turned ? Three.v2 : Three.v1, Turned ? Three.v1 : Three.v2 };
			Say(Bytes, Is, sizeof Is);
		}
		Its = TEXT("baked = ") + File(TEXT("UnrealMesh"), MoveTemp(Bytes), TEXT("mesh"));
		return Its;
	}
	FString Points, Corners;
	for (const FVector3f& Point : Data.Vertices)
	{
		Points += (Points.IsEmpty() ? TEXT("") : TEXT(", ")) + Vector(FVector(Point));
	}
	for (const FTriIndices& Three : Data.Indices)
	{
		Corners += FString::Printf(TEXT("%s%d, %d, %d"), Corners.IsEmpty() ? TEXT("") : TEXT(", "), Three.v0, Turned ? Three.v2 : Three.v1, Turned ? Three.v1 : Three.v2);
	}
	Its = TEXT("vertices = [") + Points + TEXT("], indices = [") + Corners + TEXT("]");
	return Its;
}

// The first of each kind on the entity itself, where one filter does for them, and the rest for Parts, with every one that
// goes with a bone
void FPurrBodies::Put(const TArray<FShape>& Shapes, TArray<FString>& Out)
{
	if (Shapes.IsEmpty())
	{
		return;
	}
	auto Its = [](const FShape& Shape) { return FString::Printf(TEXT("Box3D.CollisionFilter { category = %lld, mask = %lld }"), Shape.Category, Shape.Mask); };
	const FShape* First = Shapes.FindByPredicate([](const FShape& Shape) { return Shape.Rides.IsEmpty(); });
	TSet<FString> Has;
	FString Rest, Kept;
	int32 Count = 0;
	for (const FShape& Shape : Shapes)
	{
		const FString Text = FString::Printf(TEXT("Box3D.%s { %s }"), Shape.Kind, *Shape.Fields);
		if (First && Shape.Rides.IsEmpty() && Shape.Category == First->Category && Shape.Mask == First->Mask && Shape.Beside == First->Beside && !Has.Contains(Shape.Kind))
		{
			Has.Add(Shape.Kind);
			Out.Add(Text);
			continue;
		}
		FString Which;
		if (bOpen) // Kept, so that each may answer otherwise from now on
		{
			Which = FString::Printf(TEXT("Entity part%d = "), Count);
			Kept += FString::Printf(TEXT(" its.all.Add(part%d);"), Count++);
		}
		Rest += FString::Printf(TEXT("        %sSpawn(Box3D.Part { of = this }, %s, %s%s%s);\n"), *Which, *Text, *Its(Shape), *(Shape.Beside.IsEmpty() ? FString() : TEXT(", ") + Shape.Beside),
			*(Shape.Rides.IsEmpty() ? FString() : TEXT(", ") + Shape.Rides));
	}
	if (First)
	{
		Out.Add(Its(*First));
		if (!First->Beside.IsEmpty())
		{
			Out.Add(First->Beside);
		}
	}
	if (!Kept.IsEmpty())
	{
		Rest += TEXT("        world.Edit<UnrealShapes>(this, its) {") + Kept + TEXT(" }\n");
		Out.Add(TEXT("UnrealShapes"));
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

TArray<FString> FPurrBodies::Of(const AActor* Actor, TArray<FWheel>& Wheels)
{
	Wheels.Reset();
	bMaking = Actor == Sample.Get();
	bOpen = !Changed.IsEmpty() && IsOf(Actor, Changed);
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
	const FShape* First = Found.FindByPredicate([](const FShape& Shape) { return Shape.Rides.IsEmpty(); });
	Roll(Actor, bBody, First ? First->Category & MAX_uint32 : int64(1) << ECC_WorldDynamic, Wheels);
	if (!bBody)
	{
		return Out;
	}
	if (Found.IsEmpty() && !IsOf(Actor, Meshes))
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
	if (bOpen && !First) // Its ground made in the match (SetMesh) stops everything until code says otherwise
	{
		Out.Add(FString::Printf(TEXT("Box3D.CollisionFilter { category = %lld, mask = %lld }"), int64(1) << ECC_WorldStatic, ((int64(1) << Channels) - 1) | Asked));
	}
	bOpen = false;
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
			Out += Ground(Land, [this](const TCHAR* Called, TArray<uint8>&& Bytes, const TCHAR* Kind) { return File(Called, MoveTemp(Bytes), Kind); });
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
	FString Written;
	for (const TPair<FString, TArray<uint8>>& One : Files)
	{
		Written += FString::Printf(TEXT("asset List<byte> %s = \"%s\";\n"), *FPaths::GetBaseFilename(One.Key), *One.Key);
	}
	return More.IsEmpty() ? Written : Written + TEXT("component PurrParts { int Which; }\n")
		+ Handler(InLevel, TEXT("PurrAddParts"), bScales ? TEXT(", without UnrealMadeAt") : TEXT(""), TEXT(");\n"))
		+ Handler(Spawned, TEXT("PurrAddMadeParts"), TEXT(", UnrealMadeAt made, Transform at"), TEXT(", made, Transform { localScale = at.localScale });\n"));
}
