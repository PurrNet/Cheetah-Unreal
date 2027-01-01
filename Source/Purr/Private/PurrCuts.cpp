#include "PurrCuts.h"

#include "AI/Navigation/NavCollisionBase.h"
#include "Components/ShapeComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "NavAreas/NavArea.h"
#include "NavMesh/RecastNavMesh.h"
#include "NavModifierComponent.h"
#include "PhysicsEngine/BodySetup.h"
#include "PurrCharacterMovement.h"
#include "Simulated.h"
#include "UObject/UObjectIterator.h"

int64 Purr::Stops(const UActorComponent& One)
{
	const UPrimitiveComponent* Its = Cast<UPrimitiveComponent>(&One);
	int64 Out = 0;
	for (const ECollisionChannel Channel : { ECC_Pawn, ECC_Vehicle })
	{
		Out |= Its && Its->GetCollisionResponseToChannel(Channel) == ECR_Block ? int64(1) << Channel : 0;
	}
	return Out;
}

bool Purr::HasShapes(const UActorComponent& One)
{
	const UPrimitiveComponent* Its = Cast<UPrimitiveComponent>(&One);
	const UBodySetup* Setup = Its ? const_cast<UPrimitiveComponent*>(Its)->GetBodySetup() : nullptr;
	return Setup && Setup->AggGeom.GetElementCount() > 0;
}

bool Purr::IsWalked(const UClass* Area)
{
	return Area && Area->IsChildOf<UNavArea>() && Area->GetDefaultObject<UNavArea>()->GetAreaFlags();
}

Purr::ECut Purr::CutsAs(const UActorComponent& One)
{
	if (const UNavModifierComponent* Modifier = Cast<UNavModifierComponent>(&One))
	{
		return Modifier->CanEverAffectNavigation() && Modifier->IsNavigationRelevant() ? ECut::Modifier : ECut::None;
	}
	const UPrimitiveComponent* Its = Cast<UPrimitiveComponent>(&One);
	if (!Its || !Its->CanEverAffectNavigation())
	{
		return ECut::None;
	}
	const UShapeComponent* Shape = Cast<UShapeComponent>(Its);
	if (Shape && Shape->bDynamicObstacle)
	{
		return ECut::Modifier; // Whatever it collides with
	}
	if (!Its->IsQueryCollisionEnabled() || !Stops(One))
	{
		return ECut::None;
	}
	return ObstacleOf(One) ? ECut::Modifier : ECut::Solid;
}

const UNavCollisionBase* Purr::ObstacleOf(const UActorComponent& One)
{
	const UStaticMeshComponent* Its = Cast<UStaticMeshComponent>(&One);
	const UNavCollisionBase* Own = Its && Its->GetStaticMesh() ? Its->GetStaticMesh()->GetNavCollision() : nullptr;
	return Own && (Its->bOverrideNavigationExport ? bool(Its->bForceNavigationObstacle) : Own->IsDynamicObstacle()) ? Own : nullptr;
}

int32 Purr::CutBy(const ANavigationData& Nav)
{
	switch (Nav.GetRuntimeGenerationMode())
	{
	case ERuntimeGenerationType::DynamicModifiersOnly: return int32(ECut::Modifier);
	case ERuntimeGenerationType::Dynamic: return int32(ECut::Modifier) | int32(ECut::Solid);
	default: return 0;
	}
}

bool Purr::IsCut(const ASimulatedActor& Actor, const UActorComponent& One, int32 By)
{
	const ECut As = CutsAs(One);
	if (As != ECut::Solid)
	{
		return (By & int32(As)) != 0;
	}
	if (Actor.FindComponentByClass<UPurrCharacterMovement>())
	{
		return true; // Who walks is no part of the ground, wherever they stand at first
	}
	if (CastChecked<USceneComponent>(&One)->Mobility != EComponentMobility::Movable || !HasShapes(One))
	{
		return false; // It stays, or the match hasn't what to cut by
	}
	const UNavModifierComponent* Round = Actor.FindComponentByClass<UNavModifierComponent>();
	const bool bRound = Round && Round->AreaClass && CutsAs(*Round) == ECut::Modifier && !IsWalked(Round->AreaClass); // The hole that one has round it is the whole of it, and goes where it does
	return (By & (bRound ? int32(ECut::Solid) | int32(ECut::Modifier) : int32(ECut::Solid))) != 0;
}

#if WITH_EDITOR
bool Purr::IsLeftOut(const ASimulatedActor& Actor, const UActorComponent& One)
{
	const UWorld* World = Actor.GetWorld();
	if (!World || World->WorldType != EWorldType::Editor || CutsAs(One) == ECut::None) // In Play, what isn't the match's walks by Unreal's own
	{
		return false;
	}
	int32 By = 0;
	bool bAny = false;
	for (TObjectIterator<ARecastNavMesh> Nav; Nav; ++Nav) // Few there are: the level's Actors are many, and each asks
	{
		if (IsValid(*Nav) && Nav->GetWorld() == World)
		{
			By |= CutBy(**Nav);
			bAny = true;
		}
	}
	return IsCut(Actor, One, bAny ? By : CutBy(*GetDefault<ARecastNavMesh>())); // The first that's made is as Project Settings say
}
#endif
