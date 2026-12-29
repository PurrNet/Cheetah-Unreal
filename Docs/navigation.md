<!-- Written by the framework's docs tool from its shared page navigation.md: edit that page and write it again, not this file. -->

# Navigation

Simulated code finds paths over walkable ground: the shortest path between two points, the nearest walkable point, and
whether a straight walk along the ground is blocked. Every machine gets the same path, to the bit.

The ground is the navigation mesh you bake in your editor, or [what your code gives](#ground-your-code-gives). An
[agent](#an-agent) walks it for you.

## The ground you bake

Make it as for Unreal's own AI: a **Nav Mesh Bounds Volume** round the level's ground, **Build > Build Paths**, and the level
saved. Then ask from any simulated code. There is nothing to add to the level.

```cpp
UCLASS()
class AGuard : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) FVector Goal = FVector(800, 800, 0);
	UPROPERTY(EditAnywhere) float Speed = 300;
	UPROPERTY() bool bCutOff = false;

	SIMULATE() void Walk()
	{
		TArray<FVector> Corners;
		bCutOff = FMatchNavigation::FindPath(GetActorLocation(), Goal, Corners) != EPathStatus::Complete;
		for (const FVector& Corner : Corners)
		{
			if (FVector::Dist(GetActorLocation(), Corner) < 5) continue;     // it stands there already
			SetActorLocation(FMath::VInterpConstantTo(GetActorLocation(), Corner, Match::DeltaTime(), Speed));
			break;
		}
	}
};
```

| Call | Gives |
|---|---|
| `FMatchNavigation::FindPath(From, To, Corners)` | The path's corners in `Corners`, and an `EPathStatus`: `Complete`; `Partial`, as near as it gets; or `Invalid`, with no ground to walk |
| `FMatchNavigation::Nearest(Point, OnGround)` | The nearest walkable point, and `false` with no ground |
| `FMatchNavigation::Raycast(From, To, Stop)` | `true` when the walk leaves the ground, and `Stop`, where it does |
| `FMatchNavigation::For(TEXT("Large")).FindPath(...)` | The same three, over the ground of another agent, by its name in Project Settings > Navigation System |
| `FMatchNavigation::MaskOf(UNavArea_Road::StaticClass())` | The bit of an area in an area mask |

Each of the three takes an area mask last, to walk some areas alone: `MaskOf(...)` for that one, and `~MaskOf(...)` for all the
others. An area's cost counts as it does for Unreal's AI. C++ that names an area's class needs `"NavigationSystem"` in the
project's `.Build.cs`.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "NavAreas/NavArea_Obstacle.h"
#include "Simulated.h"
#include "Cart.generated.h"

UCLASS()
class ACart : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) FVector Depot = FVector::ZeroVector;
	UPROPERTY() TArray<FVector> Round;
	UPROPERTY() TArray<FVector> WayForATruck;

	ON(Spawned) void Plan()
	{
		const int32 Obstacles = FMatchNavigation::MaskOf(UNavArea_Obstacle::StaticClass());
		FMatchNavigation::FindPath(GetActorLocation(), Depot, Round, ~Obstacles);
		FMatchNavigation::For(TEXT("Large")).FindPath(GetActorLocation(), Depot, WayForATruck);
	}
};
```

In a Blueprint they are nodes under Cheetah > Match > Navigation, with the agent and the area mask as pins. World Partition's
levels and sublevels have their ground in the match whole.

A search costs far more than a step. With many walkers, use agents, which search only when they have to.

## An agent

A **Purr Path Following** component walks its Actor to where you send it, with the names of an AI Controller's moves. It walks
the Actor's **Purr Character Movement**, so add both.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Components/CapsuleComponent.h"
#include "PurrPathFollowing.h"
#include "Chaser.generated.h"

UCLASS()
class AChaser : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TObjectPtr<AChaser> Target;
	UPROPERTY() int32 Bites = 0;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrCharacterMovement> Movement;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrPathFollowing> Path;

	AChaser()
	{
		RootComponent = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
		Movement = CreateDefaultSubobject<UPurrCharacterMovement>(TEXT("Movement"));
		Path = CreateDefaultSubobject<UPurrPathFollowing>(TEXT("Path"));
	}

	SIMULATE() void Chase()
	{
		if (Target) Path->MoveToActor(Target, 150);
	}

	ON(MoveCompleted) void Arrived(const FMoveCompleted& Move)
	{
		if (Move.Result == EMoveResult::Success) Bites++;
	}
};
```

- **Asking for the same goal each tick goes on with the move**, so a chase asks every tick. `MoveToLocation` goes to a place,
  and `StopMovement`, `PauseMove` and `ResumeMove` do as an AI Controller's do.
- **The path is there in the tick you ask.** It walks the ground of the agent its capsule fits, as Unreal's AI does, or of
  the one you name in `Agent`.
- **In a Blueprint** its calls are nodes of the component, and Move Completed is an event of the Actor.

- **A HUD or an animation reads it** on any machine as simulated code does. To send it somewhere from there, send a
  [command](commands.md).

What agents don't do yet:

- **They pass through each other.** None steers round another.
- **They don't cross links**: a jump, a ladder or a door between two pieces of ground.
- **The ground is as it was baked.** An obstacle or a new wall doesn't cut into it while the match plays.

## Ground your code gives

A level made in code, a raft or a lift gives its own ground to walk. Agents walk it, and `FMatchNavigation::FindPath` finds paths
over it. It moves and turns with its object, and goes when that is destroyed.

```cpp
UCLASS()
class ARaft : public ASimulatedActor
{
	GENERATED_BODY()
public:
	ON(Spawned) void Build()
	{
		FMatchMesh Floor;
		Floor.AddGrid(FVector::ZeroVector, FVector2D(1000, 400), FIntPoint(1, 1));
		FMatchNavigation::SetGround(this, FMatchNavMesh::FromMesh(Floor));
	}
};
```

Its points are the object's own, so the mesh above lies round the raft wherever that is. Give it another mesh to change it, and
an empty one to take it away. For what a mesh is made of, see [Procedural geometry](geometry.md).

## A navigation mesh of your own

To ask one mesh and no other ground, keep a `Navigation.NavMesh` in a field and query that. Up is +Y, and the triangles face
up.

In Unreal it is `FMatchNavMesh`, over an `FMatchMesh`, with Z up and lengths in centimeters. Only triangles that face up are
walked on, so a box is its top.

The first corner is the start projected onto the mesh. On open ground a direct path usually
has just two corners, the start and the goal. A turn can lie on a tile edge, and adjacent corners
can coincide. Skip points already within reach. If none remain, stay put. On a partial path the
last point is reachable even though the goal is beyond it.

```cpp
UCLASS()
class AWalker : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FMatchNavMesh Nav;
	UPROPERTY() FVector Goal = FVector(800, 800, 0);
	UPROPERTY() FVector NextCorner = FVector::ZeroVector;
	UPROPERTY() bool bBlocked = false;

	ON(EarlySpawned) void BuildNav()
	{
		FMatchMesh Ground;
		Ground.AddGrid(FVector::ZeroVector, FVector2D(2000, 2000), FIntPoint(8, 8));
		Nav = FMatchNavMesh::FromMesh(Ground);                   // built and ready
	}

	SIMULATE() void Walk()
	{
		TArray<FVector> Corners;
		const EPathStatus Status = Nav.FindPath(GetActorLocation(), Goal, Corners);
		NextCorner = GetActorLocation();
		if (Status != EPathStatus::Invalid)
		{
			for (const FVector& Corner : Corners)
			{
				if (FVector::Dist(GetActorLocation(), Corner) <= 1) continue;
				NextCorner = Corner;
				break;
			}
		}

		FVector Stop, OnGround;
		bBlocked = Nav.Raycast(GetActorLocation(), Goal, Stop);
		if (Nav.Nearest(Goal, OnGround) >= 0) Goal = OnGround;
	}
};
```

Unreal's own navigation system and an AI Controller's Move To stay this machine's.

## What it answers

| Call | Gives |
|---|---|
| `FMatchNavMesh::FromMesh(Mesh)` | A navigation mesh built from an `FMatchMesh`, ready to ask |
| `Nav.FindPath(From, To, Corners)` | The path's corners in `Corners`, and an `EPathStatus`: `Complete`; `Partial`, as near as it gets; or `Invalid` |
| `Nav.Nearest(Point, OnSurface)` | The nearest walkable triangle's index (`-1` if none), and the nearest walkable point |
| `Nav.Raycast(From, To, Hit)` | `true` when the walk leaves the walkable surface, and `Hit`, where it leaves |
| `Nav.TriangleCount()` | How many triangles it has |

In a Blueprint they are nodes under Cheetah > Match > Navigation.

A path starts and ends at the walkable points nearest to the two you give.

## A grid with blocked cells

A floor of open cells and walls, as in a maze or a tile game: put a tile in each open cell and leave the blocked ones
out. A navigation mesh needs no weld: it joins triangles where their corners meet, so paths cross from tile to tile
and go around the gaps.

```cpp
UCLASS()
class AMazeNav : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FMatchNavMesh Nav;
	UPROPERTY() bool bReached = false;
	UPROPERTY() int32 Turns = 0;

	ON(EarlySpawned) void BuildNav()
	{
		FMatchMesh Floor;
		for (int32 Y = 0; Y < 5; Y++)
		{
			for (int32 X = 0; X < 5; X++)
			{
				if (X == 2 && Y != 4) continue;                  // a wall along X = 2, with a gap at the far end
				Floor.AddGrid(FVector(X * 100 + 50, Y * 100 + 50, 0), FVector2D(100, 100), FIntPoint(1, 1));   // a tile of a meter
			}
		}
		Nav = FMatchNavMesh::FromMesh(Floor);
	}

	// From one side of the wall to the other: Complete, around the wall through the gap
	SIMULATE() void Plan()
	{
		TArray<FVector> Corners;
		bReached = Nav.FindPath(FVector(50, 50, 0), FVector(450, 50, 0), Corners) == EPathStatus::Complete;
		Turns = Corners.Num();
	}
};
```

## Areas and costs

Each triangle has an area, `0` to `31`, and each area a cost (at least `1`). A path prefers cheap ground: a road at
cost `1` beside mud at cost `4`. Set the navigation mesh's `areas` (one a triangle) and `costs` (one an area), then
build it again.

Every call above also takes a **mask** of the areas it may use, `1 << area` for each:

```cpp
const int32 RoadsOnly = 1 << 0;
Nav.FindPath(From, To, Corners, RoadsOnly);
```

The mask comes last.

A goal inside an area the mask leaves out is moved to the nearest allowed triangle, and the path is `Complete` to
that border. A path is `Partial` when the goal is on allowed ground that can't be reached: two rooms of area `0` with a
locked doorway of another area between them.
