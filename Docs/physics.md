<!-- Written by the framework's docs tool from its shared page physics.md: edit that page and write it again, not this file. -->

# Physics

> **Partly built in Unreal** (Deterministic 3D physics (Box3D)): Bodies, simple collision with its channels, which code changes as the match runs, scenery, Landscapes, a level's Physics Constraints and the break of one heard, touches, and line, sphere, box and capsule traces by channel or kind of object and overlaps (notes/unreal/traces.md), of the match as a player saw it too (notes/unreal/rewind.md); complex collision on simulated Actors, a Landscape's holes, and a constraint's motors or one in a class that code spawns are not built.

> **Partly built in Unreal** (Deterministic CharacterController): Walking, steps, slopes, jumping, falling, crouching and platforms that move, by a component with Unreal's names; pushing is not built.

The match has a 3D physics of its own (the Box3D package): bodies that fall, collide, slide and are held by joints,
the same on every machine, rolled back and replayed with the match, and checked every tick. You make its bodies and
colliders with your engine's own tools, and your simulated code pushes them, asks the world what is where, and hears
what touched what. 2D games have [2D physics](physics2d.md).

You make the bodies with Unreal's own components: a simulated Actor's Box, Sphere and Capsule Collision and the simple
collision of its Static Meshes are its shapes, and a **Purr Body** component (Add > Purr Body) lets the physics move it.
What the level has beside its simulated Actors (meshes, Blocking Volumes, Landscapes) is the scenery they meet.

Unreal's Chaos isn't the same on two machines, so the match doesn't use it: it steps Box3D over the same collision, and
the runner puts each Actor where its body is. Leave **Simulate Physics** off on the components of a simulated Actor. A
simulated line calls the Purr Body, never the component.

## Bodies and colliders

A body is **dynamic** (gravity and pushes move it), **kinematic** (only your code moves it, and it can push
dynamic bodies) or **static** (scenery: never moves). Its colliders (boxes, spheres, capsules, convex hulls, and for scenery
triangle meshes and height maps) give it its shape and, from their volume, how it turns. A collider can be a
**trigger**: bodies pass through it and it hears what comes in and goes out. Simulated code pushes a body by an
impulse, a force or a torque, or sets its speed.

```cpp
UCLASS()
class ACrate : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrBodyComponent> Body;
	UPROPERTY() bool bWantsToJump = false;

	ACrate()
	{
		UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
		Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		RootComponent = Box;
		Body = CreateDefaultSubobject<UPurrBodyComponent>(TEXT("Body"));
	}

	SIMULATE() void Jump()
	{
		if (bWantsToJump)
			Body->AddImpulse(FVector(0, 0, 500), true);   // true: a change of its speed, whatever it weighs
	}
};
```

A body's speed and place are the match's like any field: a snapshot, a rollback and a player who joins later have them.
Move a body by its own members (its place, its speed, a push), not by the object's transform, which the physics writes
from the body after each step.

### What the match takes of an Actor

| In the editor | In the match |
|---|---|
| A Purr Body, its **Type** Dynamic or Kinematic | the body, with its Mass (0: what its shapes weigh), Gravity Scale, damping, Use CCD and locks |
| A simulated Actor with collision and no Purr Body | a kinematic body, or a static one where its root is Static |
| Box, Sphere, Capsule and convex collision, at the component's scale | the same shapes |
| Collision Presets: the Object Type and what it blocks | what meets what ([below](#layers)) |
| A component that blocks no kind of object | a trigger |
| A Physical Material's Friction, Restitution and Density | the shape's |
| A mesh set to **Use Complex Collision As Simple** | its triangles, for scenery only |

The build says what would be fallen through: a mesh that blocks and has no simple collision (Static Mesh Editor >
Collision > Add Box Simplified Collision), and a Purr Body with no collision.

In simulated code the Purr Body has Unreal's names: `AddImpulse`, `AddAngularImpulseInRadians` (both with `bVelChange`),
`AddForce` and `AddTorqueInRadians` (for this tick: call them each tick they push), `SetPhysicsLinearVelocity`,
`GetPhysicsLinearVelocity`, `GetMass`, `SetEnableGravity`, `SetLinearDamping`, `SetSimulatePhysics` (dynamic, or else
kinematic), `WakeAllRigidBodies` and the rest. In a Blueprint they're nodes of the Purr Body. Units are Unreal's:
centimeters, kilograms, Z up. `Tick` can't ask a body its speed: keep it in a `UPROPERTY` from simulated code.

`SetActorLocation` puts a dynamic body there. A kinematic one goes there over the physics step and pushes what is in its
way, so a lift is a kinematic body whose method calls `AddActorWorldOffset`. `SetActorEnableCollision(false)` takes a
body out of the match until it's true again: nothing meets it and no trace finds it.

## Joints

A joint holds two bodies to each other, or a body to the world: a weld, a hinge, a slider, a ball joint, a spring, a
rope. Its anchors are where the scene has them as the game starts, and its angles count from there, and it says
whether the two bodies it joins touch each other. A joint can **break** past
a force or a torque: the step it breaks in holds, the next holds nothing, and the joined body hears it, on every
machine, in the tick it breaks.

```cpp
UCLASS()
class AChain : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrBodyComponent> Body;
	UPROPERTY() bool bSnapped = false;
	UPROPERTY() float Held = 0;

	ON(ConstraintBroken) void Snap(const FConstraintBroken& Broken)
	{
		bSnapped = true;
		Held = Broken.Force.Size();
	}
};
```

Joints are Unreal's **Physics Constraints**, placed in the level: a Physics Constraint Actor, or the component on any
Actor. An end left empty is held to the world. What its limits leave free says what it is:

| Free or limited | The joint |
|---|---|
| nothing | a weld |
| one Angular Limit | a hinge |
| one Linear Limit | a slider |
| all three Angular Limits | a ball joint, its swings a round cone |
| everything | none: the two only pass through each other |

**Disable Collision** and the **Linear** and **Angular Breakable** thresholds go with it. `ON(ConstraintBroken)` is heard
by both Actors, each with the `Other` (null for the world) and the `Force` and `Torque` it was held by. In a Blueprint it
is **On Constraint Broken (Simulated)**.

The match has no joint for other mixes (two swings that differ, a slide with a turn) and says so for each as it's
built. A constraint's motors and soft limits do nothing yet, and one in a class your code spawns isn't made.

## Queries

Simulated code asks the match's physics what is where: a ray, a cast of a shape along a way, an overlap of a shape at
a place. A query answers from the world as the last physics step left it, the same on every machine. Ask in simulated
code: what a plain script asks is this machine's own.

```cpp
UCLASS()
class AStomper : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() bool bGrounded = false;
	UPROPERTY() bool bStomped = false;

	SIMULATE() void Look()
	{
		FHitResult Hit;
		const FVector At = GetActorLocation();
		bGrounded = Match::LineTrace(Hit, At, At - FVector(0, 0, 110), this, ECC_WorldStatic);
		if (bGrounded && Cast<ACrate>(Hit.GetActor()))
			bStomped = true;
	}
};
```

`Match::LineTrace`, `SphereTrace`, `BoxTrace` and `CapsuleTrace` stop at the first body that blocks the channel, and fill
an `FHitResult`. Each has `Multi` (what only overlaps on the way too), `ForObjects` (by kinds of object, not a channel),
and both. `SphereOverlapActors`, `BoxOverlapActors` and `CapsuleOverlapActors` find the Actors a shape meets, of the
class of the array you give them:

```cpp
UCLASS()
class ABomb : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() TArray<TObjectPtr<ACrate>> Near;

	SIMULATE() void Explode()
	{
		Match::SphereOverlapActors(Near, GetActorLocation(), 300, this);
		for (ACrate* Crate : Near)
			Crate->Body->AddImpulse((Crate->GetActorLocation() - GetActorLocation()).GetSafeNormal() * 800, true);
		Destroy();
	}
};
```

- The channel is `ECC_Visibility` where you name none. The **Pawn** preset ignores it: to hit characters, trace by
  `ECC_Pawn`, or for the object.
- The Actor you give last is passed by, or several: `{this, Shield}`, or an array of them. `Hit.GetActor()` is null for scenery.
- A channel is written out (`ECC_Pawn`, `ECC_GameTraceChannel1`), since what blocks it is worked out as the match is built.
- In a Blueprint: **Match Line Trace By Channel**, **Match Sphere Overlap Actors** and the rest, under Cheetah > Match >
  Traces, each with an array of Actors To Ignore behind its arrow. Unreal's own trace nodes ask this machine's world, and are an error in a simulated graph.

## Layers

Each collider is on a layer and meets the layers it is set to meet; a query meets the layers its mask has. Your code
can move a body to another layer as the game runs.

```cpp
UCLASS()
class AGhost : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrBodyComponent> Body;
	UPROPERTY() int32 Health = 3;

	SIMULATE() void Die()
	{
		if (Health <= 0)
			Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);   // passes the living by
	}
};
```

A layer is Unreal's **Object Type**, and what it meets is its **Collision Responses**: two bodies stop each other where
each blocks the other's type. Collision Presets work as they are. The project's own object and trace channels too, the
first 16 of them.

`Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore)`, `SetCollisionResponseToAllChannels` and
`SetCollisionObjectType` change it as the match runs, for every collision component of the Actor. The responses are
`ECR_Block`, `ECR_Overlap` and `ECR_Ignore`. A component set to **Query Only** never stops a body, whatever it answers.

## Touches

The match reports when two colliders start and stop touching. A trigger's touch is marked as a trigger's. A touch is heard in simulated
code, which may change the match; a method marked `ON(Event, Local)` hears it on this machine, for a sound or a spark.

```cpp
UCLASS()
class ACoin : public ASimulatedActor
{
	GENERATED_BODY()
};

UCLASS()
class AWallet : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Coins = 0;
	UPROPERTY() int32 Health = 100;

	ON(Touched) void Collect(const FTouched& Touch)
	{
		if (Cast<ACoin>(Touch.Other))
			Coins += 1;
	}

	ON(Hit) void Bump(const FHit& Hit)
	{
		if (Hit.Speed > 800)
			Health -= 10;
	}
};
```

`ON(Touched)` and `ON(Parted)` give the `Other` (null for scenery, or for an Actor that is gone) and `bSensor`, true where
one of the two is a trigger. `ON(Hit)` gives `Other`, `ImpactPoint`, `ImpactNormal` (the way this Actor was pushed) and
`Speed` in centimeters a second, for two that meet faster than 1 m a second. `ON(Touched, Local) UFUNCTION()` hears it on
this machine alone, for a sound or a spark.

A component that blocks some kinds of object and overlaps others does both. Two triggers don't sense each other: one of
the two has to block something. **Generate Overlap Events** must be on for a component that also blocks to hear what it
overlaps.

In a Blueprint: **On Touched (Simulated)**, **On Parted (Simulated)** and **On Hit (Simulated)**. Unreal's own Begin
Overlap and Event Hit are this machine's.

## A character

A character is a capsule your code walks: it climbs ground up to a slope limit and steps up to a step height, slides
along what it meets, and says whether it stands on the ground. It can block a dynamic body.

```cpp
UCLASS()
class AWalker : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrCharacterMovement> Movement;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UInputAction> MoveAction;
	UPROPERTY(EditDefaultsOnly) TObjectPtr<UInputAction> JumpAction;

	AWalker()
	{
		UCapsuleComponent* Capsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("Capsule"));
		Capsule->SetCollisionProfileName(TEXT("Pawn"));
		RootComponent = Capsule;
		Movement = CreateDefaultSubobject<UPurrCharacterMovement>(TEXT("Movement"));
	}

	SIMULATE(WithOwner) void Walk()
	{
		const FVector2D Way = Input::Axis2D(MoveAction);
		Movement->AddMovementInput(FVector(Way.Y, Way.X, 0));
		if (Input::Triggered(JumpAction)) Movement->Jump();
	}
};
```

`UPurrCharacterMovement` is Unreal's character movement for the match: the same names and settings (Max Walk Speed, Max
Acceleration, Ground Friction, Max Step Height, Walkable Floor Angle, Jump Z Velocity, Air Control, Crouched Half Height,
Orient Rotation To Movement and more), on any simulated Actor whose root is a Capsule Collision. It accelerates, jumps
(held up to Jump Max Hold Time), crouches with `Crouch` and `UnCrouch`, is thrown by `Launch`, and goes where the lift it
stands on goes. `Velocity`, `IsMovingOnGround()`, `IsFalling()` and `IsCrouching()` read it, and `ON(Landed)` hears how
fast it landed. In a Blueprint: Add > Purr Character Movement, and its nodes.

`ACharacter` isn't simulated. Put its Skeletal Mesh and Animation Blueprint on the simulated Actor ([Animation](animator.md)).

For a movement of your own, derive from it and override `NextVelocity` or `Move`, or call what it walks by:
`Match::MoveCapsule(Motion, 45, 45)` takes the Actor's capsule as far along `Motion` as it can go, up steps of 45 cm and
slopes of 45 degrees, and says what it met (`bFloor`, `bCeiling`, `bSide`).

A character is a kinematic body: it stops what comes at it and pushes nothing by walking. Swimming, flying and root
motion aren't there yet.

## Hitting what a player saw

A player aims at where the others were a moment ago, because of the network's delay. To check a shot against that
moment, keep a history of the bodies that can be shot, and cast the shot in the world as its owner saw it. Bodies with
no history (walls, the floor) stay solid, so a shot can't pass through them.

1. Set how far back the history goes, in seconds (below).
2. Mark the bodies that can be shot as rewound.
3. In the shooter's simulated code, ask for the world at its owner's view time and cast there. It is none where that
   is longer ago than the history keeps.

```cpp
// Project Settings > Plugins > PurrNet Cheetah > Max Rewind: 0.5
UCLASS()
class AShooter : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() bool bHitAny = false;

	SIMULATE(WithOwner) void Fire()
	{
		if (!Input::WasKeyJustPressed(EKeys::F)) return;
		FMatchRewind Past;
		if (!Match::Rewind(Past)) return;     // too long ago
		FHitResult Hit;
		const FVector From = GetActorLocation();
		bHitAny = Past.LineTrace(Hit, From, From + GetActorForwardVector() * 5000, this, ECC_Pawn);
	}
};
```

Set **Project Settings > Plugins > PurrNet Cheetah > Max Rewind** to the seconds to keep (0 keeps none), and tick
**Rewind** on the Purr Body of what can be shot. A character moved by a Purr Character Movement gets a Purr Body for this,
its Type Kinematic. `Past` has every trace and overlap `Match` has. In a Blueprint: **Match Rewind**, its Past wired to a
**Match Line Trace By Channel**.

## Unreal's own collision

The match has collision of its own, made from your components'. Unreal's stays on your simulated Actors too, for what
isn't the match's: your own `LineTraceSingleByChannel`, a component's `OnComponentBeginOverlap`, `OnClicked`, a ragdoll, an
Unreal Character that isn't simulated.

Unreal keeps it where each Actor goes, which is most of what moving one with a mesh costs. If your game asks only the match
(`Match::LineTrace`, `ON(Touched)`, `Input::GetHitResultUnderCursor`), turn it off for all simulated Actors: **Project Settings >
Plugins > PurrNet Cheetah > Unreal Collision**. Your own traces, overlaps and clicks then pass through them, and the match is as it
was. To keep one Actor's, turn it on again in its `BeginPlay`:

```cpp
UCLASS()
class AStatue : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;

	AStatue()
	{
		Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
		Mesh->SetupAttachment(RootComponent);
	}

	virtual void BeginPlay() override
	{
		Super::BeginPlay();
		Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);      // this machine's clicks and traces meet it
	}
};
```

## Where it behaves differently from Unreal

- **Chaos doesn't move a simulated body**, so its materials' combine modes, its Raise Mass to Power and its sub-stepping
  aren't there. A body weighs its size times its density: an impulse copied from another project may need another number,
  the Purr Body's `Mass`, or `bVelChange`.
- **Only scenery has a mesh's triangles.** A simulated Actor needs simple collision, as Unreal's simulated bodies do.
- **A mesh with both simple and complex collision is met by the simple one**, by traces too.
- **Two triggers don't sense each other.**
- **A trace starting inside a shape passes it by.**
- **A body's collision is changed on its Purr Body**, for all its components at once, not on one component.
- **Physics Constraints' motors and soft limits** aren't read, and a Landscape's holes and painted physical materials
  aren't there.
