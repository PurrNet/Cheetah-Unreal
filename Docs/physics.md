<!-- Written by the framework's docs tool from its shared page physics.md: edit that page and write it again, not this file. -->

# Physics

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
		UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));   // #include "Components/BoxComponent.h"
		Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		RootComponent = Box;
		Body = CreateDefaultSubobject<UPurrBodyComponent>(TEXT("Body"));   // #include "PurrBody.h"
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
| A Purr Body, its **Type** Dynamic or Kinematic | the body, with its Mass (0: what its shapes weigh), Gravity Scale, damping, Max Angular Velocity, Start Awake, Use CCD and locks |
| **Max Angular Velocity** (Project Settings > Physics) | how fast a dynamic body may spin where it has no Max Angular Velocity of its own |
| A simulated Actor with collision and no Purr Body | a kinematic body, or a static one where its root is Static |
| Box, Sphere, Capsule and convex collision, at the component's scale | the same shapes, sized with the Actor: `SetActorScale3D` on it or on one it's attached to sizes them from the next step |
| Collision Presets: the Object Type and what it blocks | what meets what ([below](#layers)) |
| A component that blocks no kind of object | a trigger |
| A Physical Material's Friction, Restitution and Density | the shape's |
| A Physical Material's **Combine Modes** | how its friction and restitution mix with the other's, as in Unreal: averaged unless it says otherwise |
| A mesh set to **Use Complex Collision As Simple** | its triangles, on scenery and on a simulated Actor with no Purr Body |
| A Landscape | the ground its collision has, its holes too |
| **Kill Z** (World Settings), and **Enable World Bounds Checks** | what falls below it is [destroyed](spawning.md#removing-it-when-they-leave) |

The build says what would be fallen through: a mesh that blocks and has no simple collision (Static Mesh Editor >
Collision > Add Box Simplified Collision), and a Purr Body with no collision. It also warns of each setting you changed
that does nothing in the match, such as a component's **Inertia Tensor Scale** or a constraint's **Projection**.

Sub-stepping and the solver's options in Project Settings > Physics are for Unreal's own physics alone.

In simulated code the Purr Body has Unreal's names: `AddImpulse`, `AddAngularImpulseInRadians` (both with `bVelChange`),
`AddForce` and `AddTorqueInRadians` (for this tick: call them each tick they push; with `bAccelChange`, whatever it
weighs), `SetPhysicsLinearVelocity`, `GetPhysicsLinearVelocity`, `GetMass`, `SetMassOverrideInKg`, `SetEnableGravity`,
`SetLinearDamping`, `SetPhysicsMaxAngularVelocityInDegrees` (and `InRadians`), `SetUseCCD`, `SetSimulatePhysics`
(dynamic, or else kinematic, which stops it), `WakeAllRigidBodies` and the rest; [a blast](#a-blast) has those that push at a
point. In a Blueprint they're nodes of the Purr Body. Units are
Unreal's: centimeters, kilograms, Z up. `Tick` can't ask a body its speed: keep it in a `UPROPERTY` from simulated code.

`SetActorLocation` puts a dynamic body there. A kinematic one goes there over the physics step and pushes what is in its
way, so a lift is a kinematic body whose method calls `AddActorWorldOffset`. Let go with `SetSimulatePhysics(true)`, it
flies on at the speed it was moved at. `SetActorEnableCollision(false)` takes a body out of the match until it's true
again: nothing meets it and no trace finds it.

## A blast

`AddRadialImpulse` pushes a body away from a blast, on what an overlap finds or on any body your code holds:

```cpp
UCLASS()
class ABarrel : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) float Strength = 60000;     // kilogram centimeters a second: 600 newton seconds
	UPROPERTY(EditAnywhere) float Radius = 600;
	UPROPERTY() bool bLit = false;

	SIMULATE() void Explode()
	{
		if (!bLit) return;
		TArray<ASimulatedActor*> Near;
		Match::SphereOverlapActors(Near, GetActorLocation(), Radius, this);
		for (ASimulatedActor* Each : Near)
			if (UPurrBodyComponent* Hit = Each->FindComponentByClass<UPurrBodyComponent>())
				Hit->AddRadialImpulse(GetActorLocation(), Radius, Strength, RIF_Linear);
		Destroy();
	}
};
```

- `RIF_Linear` is weaker the farther the body's center of mass is, and `RIF_Constant` as strong everywhere in the
  Radius; with `bVelChange` the Strength is a speed, whatever the body weighs. `AddRadialForce` does the same for this
  tick, called each tick it pushes (a black hole is a Strength under 0).
- `AddImpulseAtLocation(Impulse, Location)` and `AddForceAtLocation` push at a point of the level and turn the body about
  its center of mass. `GetPhysicsLinearVelocityAtPoint(Point)` says how fast a point that turns with it goes.
- `GetCenterOfMass()` is where its weight is centered. **Center Of Mass Offset** in the Purr Body's Details moves that, in
  the Actor's own axes, and so does `SetCenterOfMass`: lower, and a car tips over less. It and `GetMass()` answer for a
  body that doesn't simulate too.
- Each answers from the physics as the last step left it, and the method runs before the step: what it pushes moves in
  this tick's step.
- In a Blueprint they're nodes of the Purr Body, by the same names.

## Joints

A joint holds two bodies to each other, or a body to the world: a weld, a hinge, a slider, a ball joint, a spring, a
rope. Its anchors are where the scene has them as the game starts, and its angles count from there, and it says
whether the two bodies it joins touch each other. A joint can **break** past
a force or a torque: the step it breaks in holds, the next holds nothing, and it is heard, on every machine, in the
tick it breaks.

Both bodies it joined hear it, each with the other, and with the force and torque it was itself held by.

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

Joints are Unreal's **Physics Constraints**: a Physics Constraint Actor of the level, or the component on any Actor, one your
code spawns too. An end left empty is held to the world. What its limits leave free says what it is:

| Free or limited | The joint |
|---|---|
| nothing | a weld |
| one Angular Limit | a hinge |
| one Linear Limit | a slider |
| all three Angular Limits | a ball joint, its swings a round cone of 90 degrees at most |
| everything | none: the two only pass through each other |

**Disable Collision** and the **Linear** and **Angular Breakable** thresholds go with it. `ON(ConstraintBroken)` is heard
by both Actors, each with the `Other` (null for the world) and the `Force` and `Torque` it was held by. In a Blueprint it
is **On Constraint Broken (Simulated)**.

**Motors** go as Unreal's do: a **Position Target** pulls by its **Strength** and a **Velocity Target** by its
**Damping**, with a **Max Force** at the most (0 is no limit), on the axis the constraint leaves free. A door that opens
itself is a hinge about Z (Swing 1 free, the rest locked) with its Angular Motor in **Twist and Swing**, Swing's Target
Orientation on, and a yaw of 90 as the target.

Simulated code holds things, drives them and lets go of them by the component's own functions, and so does a simulated
graph by its nodes. `SetConstrainedComponents` holds two Actors as they are at that line, from where the constraint is:

```cpp
UCLASS()
class AWinch : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Hook;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPhysicsConstraintComponent> Rope;   // #include "PhysicsEngine/PhysicsConstraintComponent.h"
	UPROPERTY() TObjectPtr<AChain> Load;

	COMMAND(WithOwnership) void Grab()
	{
		if (!Load) return;
		Rope->SetWorldLocation((GetActorLocation() + Load->GetActorLocation()) / 2);
		Rope->SetConstrainedComponents(Cast<UPrimitiveComponent>(Load->GetRootComponent()), NAME_None, Hook, NAME_None);
		Rope->SetLinearBreakable(true, 5000000);
	}

	COMMAND(WithOwnership) void Drop() { Rope->BreakConstraint(); }
};
```

A `nullptr` in place of either is the one it had, as in Unreal, or the world once that's destroyed. An Actor is there until
the tick that destroys it ends, so the code that destroys a hook ties its load to the world in the next one.

Limits (`SetAngularSwing1Limit(ACM_Limited, 45)`), motors (`SetAngularVelocityTarget`, `SetAngularDriveParams`) and what
it breaks at change the same way, and `GetCurrentSwing1`, `GetConstraintForce` and `IsBroken` read it, with Unreal's
numbers: `GetConstraintForce` is the force times a tick's length, where a threshold is the force itself. Before code
drives a hinge it calls `SetAngularDriveMode(EAngularDriveMode::TwistAndSwing)`: Unreal's default, SLERP, turns only a ball
joint, and the match says when a motor turns nothing. Read angles and forces in
simulated code and keep in a `UPROPERTY` what your `Tick` shows: Unreal's own physics holds nothing on this machine, so its
`OnConstraintBroken` never comes there either.

The match has no joint for other mixes (two swings that differ, a slide with a turn) and says so for each. A soft limit is
held as a hard one.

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

### What a body would meet

Ask what an object's own body would meet if it went some way: every collider it has is moved along, turned as it is
now, and nothing in the match moves. What the body already overlaps or touches as it starts is passed by, so a body
resting on a floor can ask along it.

`Match::ActorSweep(Hit, Actor, Start, End)` moves the Actor's own collision from `Start` to `End` and says whether
something stops it; `ActorSweepMulti` fills an array with everything that would, nearest first:

```cpp
UCLASS()
class ADasher : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() float Room = 500;

	SIMULATE() void Look()
	{
		FHitResult Hit;
		const FVector Start = GetActorLocation();
		if (Match::ActorSweep(Hit, this, Start, Start + FVector(500, 0, 0)))
			Room = Hit.Distance;
		else
			Room = 500;
	}
};
```

You name no channel: the Actor meets what its own collision responses and the other's block. What it only overlaps is
passed by. In a Blueprint: **Match Actor Sweep** and **Match Multi Actor Sweep**, under Cheetah > Match > Traces.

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

## A collider turned off

**`SetCollisionEnabled`**, of any collision component your class has in a `UPROPERTY`: a box, a sphere, a capsule or a
mesh. `NoCollision` and nothing meets it and no trace finds it; `QueryAndPhysics` and it's back. `QueryOnly` stops
nothing and is still found and overlapped; `PhysicsOnly` stops bodies and is found by nothing. It changes in the step of
the tick that sets it, and each component has a switch of its own.

```cpp
#include "Components/BoxComponent.h"

UCLASS()
class AVault : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Door;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Grate;
	UPROPERTY() bool bLocked = true;

	SIMULATE() void Watch()
	{
		Door->SetCollisionEnabled(bLocked ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	}
};

UCLASS()
class AAlarm : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TObjectPtr<AVault> Vault;
	UPROPERTY() bool bRings = false;

	SIMULATE() void Listen()
	{
		if (bRings && Vault && !Vault->Grate->IsCollisionEnabled())
			Vault->Grate->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);   // another Actor's
	}
};
```

In a Blueprint: drag the component into **Simulated Tick**'s graph and use its **Set Collision Enabled**, **Get Collision
Enabled**, **Is Collision Enabled**, **Is Query Collision Enabled** and **Is Physics Collision Enabled** nodes.

The Actor's components show the match's setting on every machine. A component that is off, or Query Only, weighs nothing
while another of the Actor's is solid: its center of mass and how it turns are those of the solid ones. Set the Purr
Body's **Mass** if the Actor should keep its mass. For the whole Actor at once, write `SetActorEnableCollision(false)`.

A component your code names is kept apart, which costs a little at every tick. One no code names costs nothing more. What
a component meets stays the Actor's: `Body->SetCollisionResponseToChannel`.

## A collider's size

Your code resizes a collision component as in Unreal, `SetBoxExtent`, `SetSphereRadius`, `SetCapsuleSize`,
`SetCapsuleRadius` and `SetCapsuleHalfHeight`, and [moves it](#a-part-that-moves) on its Actor. The getters read them back,
scaled and unscaled. What it touches follows from the next step.

```cpp
#include "Components/CapsuleComponent.h"

UCLASS()
class ACroucher : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UCapsuleComponent> Pill;   // attached to the Actor's root
	UPROPERTY() bool bCrouched = false;

	COMMAND(WithOwnership) void Crouch(bool bDown)
	{
		if (bDown == bCrouched) return;
		bCrouched = bDown;
		Pill->SetCapsuleHalfHeight(bDown ? 45.f : 90.f);
		Pill->AddRelativeLocation(FVector(0, 0, bDown ? -45 : 45));   // the feet stay where they are
	}
};
```

In a Blueprint: drag the component into **Simulated Tick**'s graph and use its **Set Box Extent**, **Set Sphere Radius**,
**Set Capsule Size**, **Set Relative Location** and the others.

The Actor's scale sizes it as in Unreal, and the components show the match's size on every machine. A character that walks by its capsule crouches with
`Match::SetCapsuleHalfHeight` ([A character](#a-character)). Set the Purr Body's **Mass** if a resized Actor should keep its
weight.

## A part that moves

A door's panel on a hinge, a turret's barrel, a muzzle: name the component in a `UPROPERTY` and simulated code asks where
it is and moves it, by Unreal's own calls. Any component with a place will do: a Scene Component, an Arrow, a Camera, a
light, a mesh, a collision component. What is attached to one goes with it, and so does its collision.

```cpp
#include "Components/StaticMeshComponent.h"

UCLASS()
class AHingedDoor : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Hinge;         // at the door's edge
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Panel;    // attached to Hinge: it blocks where it is
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Handle;        // attached to Panel
	UPROPERTY() bool bOpen = false;
	UPROPERTY() float Angle = 0;

	AHingedDoor()
	{
		Hinge = CreateDefaultSubobject<USceneComponent>(TEXT("Hinge"));
		Hinge->SetupAttachment(RootComponent);
		Panel = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Panel"));
		Panel->SetupAttachment(Hinge);
		Panel->SetRelativeLocation(FVector(50, 0, 0));
		Handle = CreateDefaultSubobject<USceneComponent>(TEXT("Handle"));
		Handle->SetupAttachment(Panel);
	}

	SIMULATE() void Swing()
	{
		Angle = FMath::FInterpConstantTo(Angle, bOpen ? 90.f : 0.f, Match::DeltaTime(), 180.f);
		Hinge->SetRelativeRotation(FRotator(0, Angle, 0));
	}

	bool IsInReach(const FVector& From) const { return FVector::Dist(From, Handle->GetComponentLocation()) < 150; }
};
```

- **Asked**: `GetComponentLocation`, `GetComponentRotation`, `GetComponentQuat`, `GetComponentScale`,
  `GetComponentTransform`, `GetForwardVector`, `GetRightVector`, `GetUpVector`, and `GetRelativeLocation`,
  `GetRelativeRotation`, `GetRelativeScale3D`, `GetRelativeTransform`.
- **Said**: `SetRelativeLocation`, `SetRelativeRotation`, `SetRelativeLocationAndRotation`, `SetRelativeScale3D`,
  `SetRelativeTransform`, the same of `World`, and `AddRelativeLocation`, `AddRelativeRotation`, `AddLocalOffset`,
  `AddLocalRotation`, `AddWorldOffset` and `AddWorldRotation`. None of them sweeps: trace first where something may be in
  the way.

In a Blueprint: drag the component into **Simulated Tick**'s graph and use the same nodes, **Get World Location**, **Set
Relative Rotation**, **Get Forward Vector** and the others.

Every machine shows the parts moving smoothly between ticks. A component no simulated code names is this machine's alone.

| What | Do this |
| --- | --- |
| The Actor's root | It's the Actor: move it with `SetActorLocation` and `SetActorRotation` |
| A component on a bone, or at the end of a Spring Arm | The match has it where it rests. Ask a Purr Animator for a bone: `Animator->GetSocketLocation(TEXT("hand_r"))` |
| A camera with **Use Pawn Control Rotation** | Read which way the player looks with `Input::GetControlRotation()` |
| A Skeletal Mesh that a Purr Animator plays or with collision on its bones, a Purr Wheel, a Physics Constraint, or what carries one | Its place can be asked and not moved |
| `AttachToComponent`, `DetachFromComponent` | A component stays on the one it's made on. Attach an Actor with `AttachToActor` |
| An Actor of the level attached to a part that moves | It goes with the Actor's root. Make it a component, or move it in simulated code |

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

`ON(Touched)` and `ON(Parted)` give the `Other` (null for scenery, or for an Actor that is gone) and `bSensor`, true
where one of the two is a trigger. Each comes once for each other Actor, however many components of the two touch: as
the first two do, and as the last two let go. What one component blocks and another overlaps is told as two. `ON(Hit)`
gives `Other`, `ImpactPoint`, `ImpactNormal` (the way this Actor was pushed) and `Speed` in centimeters a second, for
two that meet faster than 1 m a second, where they met fastest. `ON(Touched, Local) UFUNCTION()` hears it on this
machine alone, for a sound or a spark.

A component that blocks some kinds of object and overlaps others does both. Two triggers don't sense each other: one of
the two has to block something.

A trigger and what comes into it both need **Generate Overlap Events** on, as in Unreal. A Skeletal Mesh has it off until you
turn it on, and so has a Static Mesh Actor. What two components block is told either way.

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
fast it landed. With Use RVOAvoidance they [go around each other](navigation.md#going-around-each-other). In a Blueprint:
Add > Purr Character Movement, and its nodes.

`ACharacter` isn't simulated. Put its Skeletal Mesh and Animation Blueprint on the simulated Actor ([Animation](animator.md)).

For a movement of your own, derive from it and override `NextVelocity` or `Move`, or call what it walks by:
`Match::MoveCapsule(Motion, 45, 45)` takes the Actor's capsule as far along `Motion` as it can go, up steps of 45 cm and
slopes of 45 degrees, and says what it met (`bFloor`, `bCeiling`, `bSide`). Steeper ground is a side and no floor: it
slides down it, as `ACharacter` does.

It pushes the bodies it walks into and presses down on the one it stands on, as `ACharacter` does and by its settings
(**Physics Interaction** in its Details: Push Force Factor, Initial Push Force Factor, Push Force Scaled To Mass, Mass,
Standing Downward Force Scale). A crate of 40 kg goes ahead of it, one of 200 kg slows it down, and one too heavy for the
force stays where it is. Untick **Enable Physics Interaction**, and it pushes nothing.

For a side scroller, tick **Constrain to Plane**: it keeps to the plane it's placed in, whatever it's told, thrown by or
stands on, and a wall that stands askew stops it. **Plane Constraint Normal** is the way the plane faces: (0, 1, 0) is the
XZ plane, (1, 0, 0) the YZ plane. A movement of your own gives it to `MoveCapsule` last.

Swimming, flying and root motion aren't there yet.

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

- **Chaos doesn't move a simulated body**, so its materials' Raise Mass to Power and its sub-stepping
  aren't there. A body weighs its size times its density: an impulse copied from another project may need another number,
  the Purr Body's `Mass`, or `bVelChange`.
- **A falling body is a little behind Unreal's**: it has Unreal's speed, but the physics takes four steps a tick. After 2
  seconds it's 12 cm less far.
- **A body turns at most a quarter of a turn a tick.** A higher Max Angular Velocity is kept, but turns it no faster: Unreal's
  own 3600 degrees a second is 60 a tick at 60 ticks a second, and at 30 it would be 120, where the body turns 90.
- **An Actor with a Purr Body doesn't have a mesh's triangles.** It needs simple collision, as Unreal's simulated bodies do.
  A simulated Actor with no Purr Body has them, and code may move it, but it doesn't carry what stands on it: a lift needs
  simple collision.
- **A mesh with both simple and complex collision is met by the simple one**, by traces too.
- **Two triggers don't sense each other.**
- **A trace starting inside a shape passes it by.**
- **A body's collision is changed on its Purr Body**, for all its components at once, not on one component.
- **A Physics Constraint's soft limits** are hard ones, and the physical materials painted on a Landscape aren't there.
