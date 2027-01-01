#include "PurrObstacles.h"

#include "AI/Navigation/NavCollisionBase.h"
#include "AI/NavigationSystemBase.h"
#include "AI/NavigationModifier.h"
#include "Algo/Reverse.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/ShapeComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "NavAreas/NavArea.h"
#include "NavModifierComponent.h"
#include "NavigationSystem.h"
#include "PhysicsEngine/BodySetup.h"
#include "PurrCharacterMovement.h"
#include "PurrNames.h"
#include "PurrNavBake.h"
#include "PurrPathFollowing.h"
#include "PurrText.h"
#include "PurrWheel.h"

using namespace PurrText;

namespace
{
	// Cut again each 10 centimeters it goes, and where it is once it stands still
	const TCHAR* const Always = TEXT("zUp = true, avoided = false, carves = true, onlyStationary = false, moveThreshold = 0.1, timeToStationary = 0.2");

	// The match's are in meters with y up, and no thinner than a centimeter (UnrealCutSides)
	FString Box(const FVector& Half)
	{
		const auto Side = [](double One) { return FMath::Max(FMath::Abs(One), 0.5) / 50; };
		return TEXT("size = ") + Vector(FVector(Side(Half.X), Side(Half.Z), Side(Half.Y)));
	}

	FString Round(double Radius, double Half)
	{
		return FString::Printf(TEXT("shape = Navigation.ObstacleShape.Round, radius = %s, height = %s"), *Number(FMath::Max(Radius, 0.5) / 100), *Number(FMath::Max(Half, 0.5) / 50));
	}

	// What's round all of them from above, and as high as they are. Those that turn from x to y keep others out
	FString Outline(TArray<FVector> Points)
	{
		Points.Sort([](const FVector& A, const FVector& B) { return A.X != B.X ? A.X < B.X : A.Y < B.Y; });
		double Low = UE_BIG_NUMBER, High = -UE_BIG_NUMBER;
		TArray<FVector2D> Way;
		const auto Go = [&Way](const FVector& To, int32 From)
		{
			const FVector2D Next(To);
			while (Way.Num() >= From + 2 && FVector2D::CrossProduct(Way.Last() - Way.Last(1), Next - Way.Last()) <= 0)
			{
				Way.Pop();
			}
			Way.Add(Next);
		};
		for (const FVector& One : Points)
		{
			Low = FMath::Min(Low, One.Z);
			High = FMath::Max(High, One.Z);
			Go(One, 0);
		}
		const int32 There = Way.Num() - 1;
		for (int32 i = Points.Num() - 2; i >= 0; i--)
		{
			Go(Points[i], There);
		}
		Way.Pop(); // The first again
		if (Way.Num() < 3)
		{
			return FString(); // It has no width
		}
		FString Corners;
		for (const FVector2D& One : Way)
		{
			Corners += FString::Printf(TEXT("%sfloat2(%s, %s)"), Corners.IsEmpty() ? TEXT("") : TEXT(", "), *Number(One.X / 100), *Number(One.Y / 100));
		}
		return FString::Printf(TEXT("shape = Navigation.ObstacleShape.Outline, outline = [%s], center = float3(0, %s, 0), height = %s"), *Corners, *Number(Low / 100), *Number(FMath::Max(High - Low, 1.0) / 100));
	}


	// Whether it's sized the other way round, by which an outline's corners go the other way
	bool IsMirrored(const AActor& Actor, const FTransform& On)
	{
		const FVector Scale = Actor.GetActorScale3D() * On.GetScale3D();
		return Scale.X * Scale.Y < 0;
	}
}

// As its attachments say: by its place in the level, no two Actors' would be the same to the last digit
FTransform FPurrObstacles::OnActor(const USceneComponent& One)
{
	FTransform Out = FTransform::Identity;
	const USceneComponent* Root = One.GetOwner()->GetRootComponent();
	for (const USceneComponent* At = &One; At && At != Root; At = At->GetAttachParent())
	{
		if (At->IsUsingAbsoluteLocation() || At->IsUsingAbsoluteRotation() || At->IsUsingAbsoluteScale() || !At->GetAttachSocketName().IsNone())
		{
			return One.GetComponentTransform().GetRelativeTransform(Root->GetComponentTransform());
		}
		Out *= At->GetRelativeTransform();
	}
	return Out;
}

// Unreal scales what's turned on its component by that one's own axes, and the match by the turned ones
FString FPurrObstacles::Place(const AActor& Actor, const FTransform& On, const FVector& Center, const FQuat& Turned, bool bBall)
{
	FVector Whole = Actor.GetActorScale3D();
	for (int32 k = 0; k < 3; k++)
	{
		Whole[k] = FMath::Abs(Whole[k]) < UE_KINDA_SMALL_NUMBER ? UE_KINDA_SMALL_NUMBER : Whole[k];
	}
	const FVector Scale = Whole * On.GetScale3D();
	const FQuat Turns = On.GetRotation() * Turned;
	FVector By;
	for (int32 k = 0; k < 3; k++)
	{
		const FVector Axis(k == 0, k == 1, k == 2), Out = Turns.RotateVector(Axis), Has = Whole * Out;
		const double Long = bBall ? Scale.GetAbsMin() : (Scale * Turned.RotateVector(Axis)).Size();
		const bool bBack = (Scale[k] < 0) != ((Has | Out) < 0);
		By[k] = Long / Has.Size() * (bBack ? -1 : 1);
	}
	const FVector At = On.GetLocation() + On.GetRotation().RotateVector(Scale * Center) / Whole;
	return FString::Printf(TEXT("Transform { localPosition = %s, localRotation = %s, localScale = %s };"), *Vector(At), *Turn(Turns), *Vector(By));
}

FPurrObstacles::FPurrObstacles(TConstArrayView<FString> Fields, FPurrNavBake& InGround) : Ground(InGround)
{
	for (const FString& Line : Fields)
	{
		TArray<FString> Words;
		const int32 Count = Line.ParseIntoArray(Words, TEXT("\t"), false);
		if (Count == 3 && Words[0] == TEXT("navobstacle"))
		{
			Lines.Emplace(Words[1], Words[2]);
		}
		else if (Count == 2 && Words[0] == TEXT("navground"))
		{
			Grounds.Add(Words[1]);
		}
	}
	bHas = Fields.Contains(TEXT("obstacles"));
	bCuts = Fields.Contains(TEXT("cuts"));
	bModifiers = Fields.Contains(TEXT("modifiers"));
	bFollows = Fields.Contains(TEXT("cutsof"));
	bSwitches = Fields.Contains(TEXT("switches"));
	bShifts = Fields.Contains(TEXT("shifts"));
	bPhysics = Fields.Contains(TEXT("physics"));
}

void FPurrObstacles::Say(const FString& Once, const FString& Why)
{
	bool bHad = false;
	Told.Add(Once, &bHad);
	if (!bHad)
	{
		Warnings.Emplace(Why, false);
	}
}

TArray<FPurrObstacles::FShape> FPurrObstacles::ShapesOf(const UPrimitiveComponent& One, Purr::ECut As, bool bBoxed)
{
	TArray<FShape> Out;
	const UBodySetup* Setup = const_cast<UPrimitiveComponent&>(One).GetBodySetup();
	if (!Setup)
	{
		return Out;
	}
	for (const FKSphereElem& Its : Setup->AggGeom.SphereElems)
	{
		const bool bBall = !bBoxed && As == Purr::ECut::Solid;
		Out.Add({ bBoxed ? Box(FVector(Its.Radius)) : bBall ? TEXT("shape = Navigation.ObstacleShape.Ball, radius = ") + Number(FMath::Max(Its.Radius, 0.5f) / 100) : Round(Its.Radius, Its.Radius), Its.Center, FQuat::Identity, bBall });
	}
	for (const FKBoxElem& Its : Setup->AggGeom.BoxElems)
	{
		Out.Add({ Box(FVector(Its.X, Its.Y, Its.Z) / 2), Its.Center, Its.Rotation.Quaternion() });
	}
	for (const FKSphylElem& Its : Setup->AggGeom.SphylElems)
	{
		Out.Add({ bBoxed ? Box(FVector(Its.Radius, Its.Radius, Its.Length)) : Round(Its.Radius, Its.Length / 2 + Its.Radius), Its.Center, Its.Rotation.Quaternion() });
	}
	for (const FKConvexElem& Its : Setup->AggGeom.ConvexElems)
	{
		if (bBoxed)
		{
			Out.Add({ Box(Its.ElemBox.GetExtent()), Its.ElemBox.GetCenter(), Its.GetTransform().GetRotation() });
			continue;
		}
		TArray<FVector> Points;
		for (const FVector& Point : Its.VertexData)
		{
			Points.Add(As == Purr::ECut::Solid ? Its.GetTransform().TransformPosition(Point) : Point); // Unreal's obstacles are so
		}
		if (const FString Is = Outline(MoveTemp(Points)); !Is.IsEmpty())
		{
			Out.Add({ Is });
		}
	}
	return Out;
}

// A Static Mesh that is a Dynamic Obstacle, as its own settings have it
TArray<FPurrObstacles::FShape> FPurrObstacles::ShapesOf(const UStaticMesh& Mesh, const UClass*& Area)
{
	FCompositeNavModifier All;
	Mesh.GetNavCollision()->GetNavigationModifier(All, FTransform::Identity);
	TArray<FShape> Out;
	for (const FAreaNavModifier& One : All.GetAreas())
	{
		Area = One.GetAreaClass();
		FConvexNavAreaData Its;
		if (One.GetShapeType() != ENavigationShapeType::Convex)
		{
			continue;
		}
		One.GetConvex(Its);
		TArray<FVector> Points;
		for (const FVector& Point : Its.Points)
		{
			Points.Append({ FVector(Point.X, Point.Y, Its.MinZ), FVector(Point.X, Point.Y, Its.MaxZ) });
		}
		if (const FString Is = Points.Num() ? Outline(MoveTemp(Points)) : FString(); !Is.IsEmpty())
		{
			Out.Add({ Is });
		}
	}
	return Out;
}

// The one that a meta area stands for: an obstacle in the match is one area to everyone who walks
const UClass* FPurrObstacles::AreaFor(const UClass* Area, const AActor& Actor)
{
	const UNavAreaBase* Is = Area ? Area->GetDefaultObject<UNavAreaBase>() : nullptr;
	if (!Is || !Is->IsMetaArea())
	{
		return Area;
	}
	const UClass* Out = nullptr;
	for (const FNavDataConfig& Agent : GetDefault<UNavigationSystemV1>()->GetSupportedAgents())
	{
		const UClass* One = UNavAreaBase::PickAreaClassForAgent(const_cast<UClass*>(Area), Actor, Agent);
		if (Out && One != Out)
		{
			Say(TEXT("meta ") + Area->GetPathName(), FString::Printf(TEXT("%s has the Area Class %s, which is another for each agent, and in the match one is the same for everyone: here %s, as the first agent has it. Choose that one, or another, in its Details."),
				*Actor.GetActorNameOrLabel(), *Area->GetName(), *Out->GetName()));
			break;
		}
		Out = Out ? Out : One;
	}
	return Out;
}

void FPurrObstacles::Read(const AActor* Actor, bool bSpawned, FPurrBodies& Bodies)
{
	Holder = Actor;
	Cuts.Reset();
	const int32 By = Ground.By();
	const bool bSolid = (By & int32(Purr::ECut::Solid)) && !Actor->FindComponentByClass<UPurrCharacterMovement>(); // Who walks is no part of the ground
	const bool bAnswers = FPurrBodies::IsOf(Actor, Bodies.Changed);
	TInlineComponentArray<UActorComponent*> All(Actor);
	All.Sort([](const UActorComponent& A, const UActorComponent& B) { return A.GetFName().LexicalLess(B.GetFName()); });
	const FString Whose = Actor->GetActorNameOrLabel();
	const FString Class = Actor->GetClass()->GetPathName();
	FString Changes, Built; // What of it the match cuts by, and what of it Build Paths leaves in the ground
	for (const UActorComponent* One : All)
	{
		const Purr::ECut As = Purr::CutsAs(*One);
		if (const UNavModifierComponent* Modifier = Cast<UNavModifierComponent>(One))
		{
			const bool bNow = As == Purr::ECut::Modifier;
			if (!bNow && !bModifiers)
			{
				continue;
			}
			if (bNow && Modifier->AreaClassToReplace)
			{
				Say(TEXT("replaces ") + Class + Modifier->GetName(), FString::Printf(TEXT("%s's %s has Area Class to Replace set, and in the match a Nav Modifier changes all the ground it's over. Clear it, and have the Nav Modifier over that ground alone."), *Whose, *Modifier->GetName()));
			}
			if (bNow && Modifier->NavMeshResolution != ENavigationDataResolution::Invalid)
			{
				Say(TEXT("resolution ") + Class + Modifier->GetName(), FString::Printf(TEXT("%s's %s has a Nav Mesh Resolution, which does nothing in the match: what it blocks there is as exact as its Actor's collision. Set it to Invalid."), *Whose, *Modifier->GetName()));
			}
			FCut Cut;
			Cut.As = Purr::ECut::Modifier;
			Cut.By = Modifier;
			Cut.Area = AreaFor(Modifier->AreaClass, *Actor);
			Cut.Under = bool(Modifier->bIncludeAgentHeight);
			Cut.bCuts = bNow && Cut.Area;
			const int32 Had = Cuts.Num();
			for (const UActorComponent* Other : All)
			{
				const UPrimitiveComponent* Met = Cast<UPrimitiveComponent>(Other);
				if (Met && Met->IsRegistered() && Met->IsCollisionEnabled() && Met->CanEverAffectNavigation() && !FPurrBodies::WheelOver(Met))
				{
					Cut.Of = Met;
					Cut.Form = 1;
					Cut.Shapes = ShapesOf(*Met, Purr::ECut::Modifier, true);
					if (Cut.Shapes.Num())
					{
						Cuts.Add(Cut);
					}
				}
			}
			if (Cuts.Num() == Had) // Its own box, which Unreal turns with the Actor and doesn't size with it
			{
				Cut.Of = nullptr;
				Cut.Form = 2;
				Cut.Shapes.Reset();
				Cut.Shapes.AddDefaulted_GetRef().Fields = Box(Modifier->FailsafeExtent);
				Cut.At[0].SetScale3D(FVector::OneVector / Actor->GetActorScale3D().GetAbs().ComponentMax(FVector(UE_KINDA_SMALL_NUMBER)));
				Cuts.Add(Cut);
			}
			if (Cut.bCuts)
			{
				Changes = Changes.IsEmpty() ? Modifier->GetName() : Changes;
			}
			continue;
		}
		const UPrimitiveComponent* Part = Cast<UPrimitiveComponent>(One);
		if (!Part || FPurrBodies::WheelOver(Part))
		{
			continue;
		}
		const UShapeComponent* Shape = Cast<UShapeComponent>(Part);
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Part);
		const bool bNamed = Bodies.Names(Part); // Code may change it
		const bool bMeshes = As == Purr::ECut::Modifier && !Shape;
		if (As == Purr::ECut::Modifier || (Shape && bCuts && bNamed))
		{
			FCut Cut;
			Cut.As = Purr::ECut::Modifier;
			Cut.Of = Part;
			Cut.By = Part;
			Cut.Area = Shape ? Shape->GetDesiredAreaClass().Get() : nullptr;
			Cut.Shapes = bMeshes ? ShapesOf(*Mesh->GetStaticMesh(), Cut.Area) : ShapesOf(*Part, Purr::ECut::Modifier, false);
			Cut.Area = AreaFor(Cut.Area, *Actor);
			Cut.Under = bMeshes;
			Cut.bCuts = As == Purr::ECut::Modifier && Cut.Area;
			if (Cut.bCuts)
			{
				Changes = Changes.IsEmpty() ? Part->GetName() : Changes;
			}
			if (Cut.Shapes.Num() && (Cut.bCuts || bCuts))
			{
				Cuts.Add(MoveTemp(Cut));
			}
		}
		// ...or may be solid later, by what code changes of it
		const bool bMay = !bMeshes && ((bNamed && bCuts) || (As == Purr::ECut::None && Part->CanEverAffectNavigation() && ((bNamed && bSwitches) || (bAnswers && Part->IsQueryCollisionEnabled()))));
		if (As != Purr::ECut::Solid && !bMay)
		{
			continue;
		}
		const bool bMoves = bSpawned || Part->Mobility == EComponentMobility::Movable;
		if (!bSolid || !bMoves)
		{
			Built = As == Purr::ECut::Solid && Built.IsEmpty() && !bSpawned && Part->Mobility == EComponentMobility::Movable && !Purr::IsCut(*CastChecked<ASimulatedActor>(Actor), *Part, By) ? Part->GetName() : Built;
			continue;
		}
		FCut Cut;
		Cut.As = Purr::ECut::Solid;
		Cut.Of = Part;
		Cut.Shapes = ShapesOf(*Part, Purr::ECut::Solid, false);
		Cut.Blocks = Purr::Stops(*Part);
		Cut.bCuts = As == Purr::ECut::Solid;
		if (Cut.Shapes.IsEmpty())
		{
			// What the match has no shape of is said with its collision, but a mesh of triangles, which that may have
			const UBodySetup* Setup = const_cast<UPrimitiveComponent*>(Part)->GetBodySetup();
			if (Cut.bCuts && Setup && (!bPhysics || Setup->GetCollisionTraceFlag() == CTF_UseComplexAsSimple))
			{
				Say(TEXT("triangles ") + Class + Part->GetName(), FString::Printf(TEXT("%s's %s collides by its triangles alone, and the match's NavMeshes are cut by simple collision, so paths lead through it. Give its mesh that in the Static Mesh Editor (Collision > Add Box Simplified Collision), or the Actor a Nav Modifier."), *Whose, *Part->GetName()));
			}
			continue;
		}
		if (const FVector Size = Part->Bounds.BoxExtent * 2; Cut.bCuts && Size.X >= 300 && Size.Y >= 300 && Size.Z <= 100 && !FPurrBodies::IsOf(Actor, Grounds) && !Grounds.Contains(TEXT("*")))
		{
			Say(TEXT("floor ") + Class + Part->GetName(), FString::Printf(TEXT("%s's %s is as wide and low as a floor, and may move: paths go round it, and none leads over it. If it never moves, set its Mobility to Static and build paths. Else have simulated code give it ground of its own, with FMatchNavigation::SetGround or Match Navigation Set Ground."), *Whose, *Part->GetName()));
		}
		if (const UInstancedStaticMeshComponent* Many = Cast<UInstancedStaticMeshComponent>(Part))
		{
			Cut.At.Reset();
			for (int32 i = 0; i < Many->GetInstanceCount(); i++)
			{
				Many->GetInstanceTransform(i, Cut.At.AddDefaulted_GetRef());
			}
		}
		Cuts.Add(MoveTemp(Cut));
	}
	if (!Changes.IsEmpty() && !Built.IsEmpty() && (By & int32(Purr::ECut::Modifier)))
	{
		Say(TEXT("built ") + Class + Built, FString::Printf(TEXT("%s's %s is solid, so Build Paths leaves a hole where it stands, which stays when the Actor moves or its %s doesn't block any more. Untick Can Ever Affect Navigation in the Details of %s, or set the NavMesh's Runtime Generation to Dynamic. Then build paths."),
			*Whose, *Built, *Changes, *Built));
	}
	const FVector Stands = Actor->GetActorLocation();
	const bool bWalks = (By & int32(Purr::ECut::Modifier)) && Actor->FindComponentByClass<UPurrPathFollowing>();
	for (const FCut& Cut : Cuts)
	{
		// One beside it is a hole that others go round, and dear ground is only dear to itself too, as it's in Unreal
		if (bWalks && Cut.bCuts && Cut.As == Purr::ECut::Modifier && !Purr::IsWalked(Cut.Area) && (!Cut.Of || Cut.Of->Bounds.GetBox().IsInsideXY(Stands)))
		{
			Errors.Add(FString::Printf(TEXT("%s has a Purr Path Following, and its %s cuts away the ground it stands on, as its Area Class is %s, so it could go nowhere. Choose NavArea_Obstacle there, or untick its Can Ever Affect Navigation, and turn that on in simulated code while the Actor stays where it is."),
				*Whose, *Cut.By->GetName(), *Cut.Area->GetName()));
		}
		bNeeds |= !bHas && Cut.bCuts && ((By & int32(Cut.As)) || (Grounds.Num() && Cut.As == Purr::ECut::Modifier));
		if (bHas && bShifts && Cut.Of && Bodies.Shifted(Actor, Cut.Of))
		{
			Bodies.Goes(Cut.Of);
		}
	}
	if (FString& Whom = bSpawned ? FirstSpawned : First; Whom.IsEmpty() && !Changes.IsEmpty())
	{
		Whom = FString::Printf(TEXT("%s's %s"), *Whose, *Changes);
	}
}

void FPurrObstacles::Write(const FPurrBodies& Bodies, TArray<FPurrBodies::FChild>& Children)
{
	if (!bHas)
	{
		return;
	}
	// UnrealCuts { On = true, Area = -1 }: what one that code names cuts by
	const auto CutsOf = [this](const UActorComponent& One)
	{
		const UShapeComponent* Shape = Cast<UShapeComponent>(&One);
		const UNavModifierComponent* Modifier = Cast<UNavModifierComponent>(&One);
		const bool bMesh = Purr::ObstacleOf(One) != nullptr;
		const UClass* Area = Shape ? Shape->GetDesiredAreaClass().Get() : Modifier ? Modifier->AreaClass.Get() : nullptr;
		if (bMesh)
		{
			ShapesOf(*CastChecked<UStaticMeshComponent>(&One)->GetStaticMesh(), Area);
		}
		const bool bOn = Shape ? Shape->bDynamicObstacle : Modifier ? Modifier->IsNavigationRelevant() : bMesh;
		const FString Is = Ground.NumberOf(AreaFor(Area, *Holder));
		TArray<FString> Has;
		if (bOn) Has.Add(TEXT("On = true"));
		if (!One.CanEverAffectNavigation()) Has.Add(TEXT("Affects = false"));
		if (Is != TEXT("0")) Has.Add(TEXT("Area = ") + Is);
		return Has.IsEmpty() ? FString(TEXT("UnrealCuts;")) : TEXT("UnrealCuts { ") + FString::Join(Has, TEXT(", ")) + TEXT(" };");
	};
	TMap<const UActorComponent*, FString> Names; // Those the match has an entity for
	for (FPurrBodies::FChild& Child : Children)
	{
		if (!Child.bPlace || !Child.Is)
		{
			continue;
		}
		Names.Add(Child.Is, Child.Name);
		if (bCuts && Child.Name.StartsWith(TEXT("PurrShape")))
		{
			Child.Text = Child.Text.LeftChop(1) + CutsOf(*Child.Is) + TEXT(" }");
		}
	}
	int32 Modifiers = 0, Count = 0;
	for (const FCut& Cut : Cuts)
	{
		const UNavModifierComponent* Modifier = Cast<UNavModifierComponent>(Cut.By);
		if (bModifiers && Modifier && !Names.Contains(Modifier))
		{
			FPurrBodies::FChild& Child = Children.AddDefaulted_GetRef();
			Child.Is = Modifier;
			Child.bPlace = true;
			Child.Name = FString::Printf(TEXT("PurrModifier%d"), Modifiers++);
			Child.Text = FString::Printf(TEXT("entity %s { UNavModifierComponent { Which = %llu, FailsafeExtent = %s, bIncludeAgentHeight = %s }; %s }"), *Child.Name, Purr::ComponentKey(*Modifier),
				*Vector(Modifier->FailsafeExtent), Said(Modifier->bIncludeAgentHeight), *CutsOf(*Modifier));
			Names.Add(Modifier, Child.Name);
		}
	}
	for (const FCut& Cut : Cuts)
	{
		const bool bSolid = Cut.As == Purr::ECut::Solid, bWalked = Purr::IsWalked(Cut.Area);
		const FString* Of = bFollows && Cut.Of ? Names.Find(Cut.Of) : nullptr;
		const FString* By = bFollows && Cut.By && (Cut.Form ? bModifiers : bCuts) ? Names.Find(Cut.By) : nullptr;
		if (!Cut.bCuts && !By && !(bSolid && bFollows))
		{
			continue; // And nothing would have it do so
		}
		const FTransform On = Cut.Of ? OnActor(*Cut.Of) : FTransform::Identity;
		for (const FTransform& Instance : Cut.At)
		{
			const FTransform Whole = Instance * On;
			for (const FShape& Shape : Cut.Shapes)
			{
				FString Fields = Shape.Fields;
				if (IsMirrored(*Holder, Whole) && Fields.Contains(TEXT("outline = [")))
				{
					FString Before, Corners, After;
					Fields.Split(TEXT("["), &Before, &After);
					After.Split(TEXT("]"), &Corners, &After);
					TArray<FString> Each;
					Corners.Replace(TEXT("), "), TEXT(")|")).ParseIntoArray(Each, TEXT("|"));
					Algo::Reverse(Each);
					Fields = Before + TEXT("[") + FString::Join(Each, TEXT(", ")) + TEXT("]") + After;
				}
				if (!Cut.bCuts) Fields += TEXT(", enabled = false");
				if (bWalked) Fields += FString::Printf(TEXT(", area = %s - 1"), *Ground.NumberOf(Cut.Area));
				if (bSolid) Fields += TEXT(", kinds = 2, steps = true");
				if (Cut.Under.IsSet()) Fields += FString(TEXT(", under = ")) + Said(*Cut.Under);
				FPurrBodies::FChild& Child = Children.AddDefaulted_GetRef();
				Child.Name = FString::Printf(TEXT("PurrObstacle%d"), Count++);
				Child.Text = FString::Printf(TEXT("entity %s { %s Navigation.Obstacle { %s, %s };"), *Child.Name, *Place(*Holder, Whole, Shape.Center, Shape.Turn, Shape.bBall), *Fields, Always);
				if (Of || By || (bSolid && bFollows))
				{
					TArray<FString> Has;
					const FTransform At = FTransform(Shape.Turn, Shape.Center) * Instance;
					if (Of) Has.Add(TEXT("Of = ") + *Of);
					if (Of && !At.GetLocation().IsZero()) Has.Add(TEXT("At = ") + Vector(At.GetLocation()));
					if (Of && !At.GetRotation().IsIdentity(1e-9)) Has.Add(TEXT("Turn = ") + Turn(At.GetRotation()));
					if (By) Has.Add(TEXT("By = ") + *By);
					if (Cut.Form) Has.Add(FString::Printf(TEXT("Form = %d"), Cut.Form));
					Child.Text += Has.IsEmpty() ? FString(TEXT(" UnrealCut;")) : TEXT(" UnrealCut { ") + FString::Join(Has, TEXT(", ")) + TEXT(" };");
				}
				if (bSolid && bFollows)
				{
					Child.Text += FString::Printf(TEXT(" UnrealSolid { Blocks = %lld };"), Cut.Blocks);
				}
				Child.Text += TEXT(" }");
			}
		}
	}
}

void FPurrObstacles::Stands(const AActor& Plain, const AActor& By)
{
	TInlineComponentArray<UPrimitiveComponent*> All(&Plain);
	for (const UPrimitiveComponent* One : All)
	{
		if (One->Mobility == EComponentMobility::Movable && (int32(Purr::CutsAs(*One)) & Ground.By()))
		{
			const FString Name = Plain.GetActorNameOrLabel();
			Say(TEXT("plain ") + Plain.GetPathName(), FString::Printf(TEXT("%s points at %s, whose %s blocks the ground where it stood when paths were built, and there alone if simulated code moves it. Make its class derive from ASimulatedActor, or set its Mobility to Static if it never moves."),
				*By.GetActorNameOrLabel(), *Name, *One->GetName()));
			return;
		}
	}
}

void FPurrObstacles::SayStill(const UWorld* Level)
{
	const FString Package = Level ? UWorld::RemovePIEPrefix(Level->GetOutermost()->GetName()) : FString();
	const TPair<FString, FString>* Line = Level ? nullptr : Lines.FindByPredicate([this](const TPair<FString, FString>& One) { return Ground.IsIn(One.Key); });
	const FString Who = Level ? First : !FirstSpawned.IsEmpty() ? FirstSpawned : Line ? FString(TEXT("This")) : FString();
	for (const TPair<FString, TArray<FString>>& One : Ground.Still)
	{
		// What code spawns, and what it blocks itself, may be in each level
		if (Who.IsEmpty() || (Level && One.Key != Package) || Told.Contains(TEXT("still ") + One.Key))
		{
			continue;
		}
		Told.Add(TEXT("still ") + One.Key);
		const FString Why = FString::Printf(TEXT("%s changes no paths over %s, whose Runtime Generation is Static: that stays as it was built. Set it to Dynamic Modifiers Only in its Details, and in Project Settings > Navigation Mesh for the next one that's made. Then choose Build > Build Paths and save the level."),
			*Who, *FString::Join(One.Value, TEXT(" and ")));
		if (!Level && FirstSpawned.IsEmpty() && Line)
		{
			Warnings.Add(FPurrSaid::Of(Line->Value, TEXT(""), Why, false));
		}
		else
		{
			Warnings.Emplace(Why, false);
		}
	}
	First.Reset();
}

// That goes by the Actor's other components, and by the NavMeshes (Purr::IsLeftOut), and Unreal asks it only of what is edited
void FPurrObstacles::Edited(UObject* What, FPropertyChangedEvent& Event)
{
	const UWorld* World = What && Event.ChangeType != EPropertyChangeType::Interactive ? What->GetWorld() : nullptr;
	if (!World || World->WorldType != EWorldType::Editor)
	{
		return;
	}
	const auto Ask = [](const ASimulatedActor& Actor)
	{
		for (UActorComponent* One : TInlineComponentArray<UActorComponent*>(&Actor))
		{
			if (One->IsRegistered())
			{
				FNavigationSystem::UpdateComponentData(*One);
			}
		}
	};
	const UActorComponent* Part = Cast<UActorComponent>(What);
	if (const ASimulatedActor* Its = Cast<ASimulatedActor>(Part ? Part->GetOwner() : Cast<AActor>(What)))
	{
		Ask(*Its);
	}
	else if (What->IsA<ANavigationData>())
	{
		for (TActorIterator<ASimulatedActor> One(World); One; ++One)
		{
			Ask(**One);
		}
	}
}
