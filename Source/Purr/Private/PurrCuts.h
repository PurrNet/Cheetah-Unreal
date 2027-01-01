#pragma once

#include "CoreMinimal.h"

class ANavigationData;
class ASimulatedActor;
class UActorComponent;
class UNavCollisionBase;

// What of a simulated Actor's cuts the level's NavMeshes in the match, as Unreal's own components and settings say it
// (compiler/unreal/obstacles.inc)
namespace Purr
{
	enum class ECut : uint8
	{
		None,
		Modifier = 1, // A Dynamic Obstacle, a Static Mesh that is one, or a Nav Modifier
		Solid = 2     // What's solid of it, where a NavMesh is made anew with that
	};

	/** As what a component cuts them, as it is now. */
	PURR_API ECut CutsAs(const UActorComponent& One);

	/** What a Static Mesh cuts by that is a Dynamic Obstacle, by its own setting or its component's. None where it's ground. */
	PURR_API const UNavCollisionBase* ObstacleOf(const UActorComponent& One);

	/** The two of those that change a NavMesh as the match goes, a bit each, by its Runtime Generation. */
	PURR_API int32 CutBy(const ANavigationData& Nav);

	/** Whom a component's collision stops of those that Unreal makes a NavMesh by, a bit for its channel each: a Pawn and a Vehicle. */
	PURR_API int64 Stops(const UActorComponent& One);

	/** Whether its collision has shapes, which is all the match cuts by: a mesh may have triangles alone. */
	PURR_API bool HasShapes(const UActorComponent& One);

	/** Whether anyone may walk an area. Where nobody does it's a hole: UNavArea_Null. */
	PURR_API bool IsWalked(const UClass* Area);

	/** Whether the match cuts the hole of one by itself, where its NavMeshes are changed by By (CutBy). */
	PURR_API bool IsCut(const ASimulatedActor& Actor, const UActorComponent& One, int32 By);

#if WITH_EDITOR
	/** Whether Build Paths leaves it out, as one the match cuts itself: a hole that's built in would stay when it moves or goes. */
	PURR_API bool IsLeftOut(const ASimulatedActor& Actor, const UActorComponent& One);
#endif
}
