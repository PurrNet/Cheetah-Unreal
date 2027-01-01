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

- **It crosses [links](#jumps-and-ladders)**: a jump, a ladder or a drop between two pieces of ground.
- **A HUD or an animation reads it** on any machine as simulated code does. To send it somewhere from there, send a
  [command](commands.md).
- **A crowd sent to one spot doesn't settle there.** It pushes and circles, so send each agent to a place of its own.

### Doors and crates

A box, sphere or capsule component with **Dynamic Obstacle** on is in the way of the match's agents, as it is of Unreal's AI,
wherever it moves. Paths lead around it, or up to it where it shuts the only way. Turned off, it lets them through:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Components/BoxComponent.h"
#include "NavAreas/NavArea_Null.h"
#include "Simulated.h"
#include "Door.generated.h"

UCLASS()
class ADoor : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Box;

	ADoor()
	{
		RootComponent = Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
		Box->SetBoxExtent(FVector(100, 10, 100));
		Box->bDynamicObstacle = true;
		Box->SetAreaClassOverride(UNavArea_Null::StaticClass());
	}

	COMMAND(WithSender) void Push(FPlayerID Sender) { Box->bDynamicObstacle = !Box->bDynamicObstacle; }
};
```

- **Let the ground change first.** Select the level's RecastNavMesh, set its **Runtime Generation** to **Dynamic Modifiers
  Only**, and build paths again. With **Static**, as it is at first, nothing changes the ground. With **Dynamic**, all that
  blocks and can move does, with no setting of its own.
- **`NavArea_Null` is a hole.** Without it the area is `NavArea_Obstacle`: agents go around while there's another way, and
  straight through where there's none.
- **For a crate or any other mesh**, add a **Nav Modifier** component. Its area is `NavArea_Null` at first, and `SetAreaClass`
  changes it.
- **What code makes** can block too: `FMatchNavObstacle Wall; Wall.BoxExtent = FVector(200, 20, 100);` and
  `FMatchNavigation::SetObstacle(this, Wall);`. `FMatchNavigation::RemoveObstacle(this);` takes it away. Both are nodes in a
  Blueprint, and so are Set Area Class and Set Navigation Relevancy of a Nav Modifier.

### Jumps and ladders

Unreal's own **Nav Link Proxy** joins two pieces of ground, and the match's agents go over it. A **simple link** needs no code:
who comes to it walks straight on, and falls where the ground ends. So it's a way down.

For a gap or a way up, tick **Smart Link Is Relevant** and put both ends of its Smart Link on the ground. The Actor that comes
to it hears so, and your code takes it across:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Components/CapsuleComponent.h"
#include "Kismet/GameplayStatics.h"
#include "PurrPathFollowing.h"
#include "Raider.generated.h"

UCLASS()
class ARaider : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrCharacterMovement> Movement;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrPathFollowing> Path;

	ARaider()
	{
		RootComponent = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
		Movement = CreateDefaultSubobject<UPurrCharacterMovement>(TEXT("Movement"));
		Path = CreateDefaultSubobject<UPurrPathFollowing>(TEXT("Path"));
	}

	ON(SmartLinkReached) void Jump(const FSmartLinkReached& Link)
	{
		FVector Speed;
		if (UGameplayStatics::SuggestProjectileVelocity_CustomArc(this, Speed, GetActorLocation(), Link.Destination))
		{
			Movement->Launch(Speed, true, true);
		}
	}
};
```

- **It goes on by itself** once it's across. `Link.Link` is the Nav Link Proxy, and `Link.Destination` is where the Actor's own
  location is at the other end.
- **Code switches a smart link**: `Gate->SetSmartLinkEnabled(false);`, where `Gate` is a `TObjectPtr<ANavLinkProxy>` of yours.
  Who's on the way there takes another way, or stops as near as it gets. Simple links stay as they were when paths were built.
- **A one-way link goes the way its arrow points**, a Right To Left one too. (Unreal 5.8's own AI crosses that one the other way
  round.)
- **What code makes** can have links too, such as a plank:
  `FMatchNavigation::SetLinks(this, { FNavigationLink(FVector(-200, 0, 0), FVector(200, 0, 0)) });`. They go where the Actor
  goes, and an empty list takes them away.
- **In a Blueprint** the event is On Smart Link Reached (Simulated), of the Actor that walks. The calls above are nodes.

### Going around each other

Tick **Use RVOAvoidance** on the Purr Character Movement of each, as on Unreal's own. It's off at first. Two that meet each
make half the way, and one with an **Avoidance Weight** of 1 goes straight on while the others go around it: a player's.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Components/CapsuleComponent.h"
#include "PurrCharacterMovement.h"
#include "Zombie.generated.h"

UCLASS()
class AZombie : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrCharacterMovement> Movement;
	UPROPERTY() bool bCharges = false;

	AZombie()
	{
		RootComponent = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
		Movement = CreateDefaultSubobject<UPurrCharacterMovement>(TEXT("Movement"));
		Movement->bUseRVOAvoidance = true;
		Movement->AvoidanceConsiderationRadius = 250;
	}

	SIMULATE() void Walk()
	{
		Movement->SetAvoidanceEnabled(!bCharges);
		Movement->AddMovementInput(GetActorForwardVector());
	}
};
```

- **It needs no Purr Path Following.** With one, they stay on the walkable ground as they go around.
- **It steers on the ground alone**, and never one that stands still: the others go around it.
- **Groups say who goes around whom**: Avoidance Group, Groups To Avoid and Groups To Ignore, under Advanced.
- **In a Blueprint** the settings are variables of the component, and Set Avoidance Enabled is a node.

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

[Obstacles](#doors-and-crates) keep agents half a meter off, the radius of who walks. For wider ones say it as you give the
ground: `FMatchNavigation::SetGround(this, Ground, 100);`.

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
