<!-- Written by the framework's docs tool from its shared page scripts.md: edit that page and write it again, not this file. -->

# Simulated scripts

A script is part of the match when it is a class that derives from `ASimulatedActor`. Every machine runs the match's code the same way, on
the same ticks, with the same values: it is predicted, rolled back and checked every tick. Every other script (a HUD,
a camera, a sound) stays a plain script and runs on this machine alone.

```cpp
UCLASS()
class AEnemy : public ASimulatedActor                    // in place of AActor, in a level or spawned
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) int32 Hp = 3;                // the match's: the same on every machine
	UPROPERTY(EditAnywhere) float Speed = 200;           // the match's, set in Details
	UPROPERTY(EditAnywhere) TObjectPtr<AEnemy> Leader;   // another simulated Actor
	float Flash = 0;                                     // no UPROPERTY: this machine's
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> Cry;  // one of Unreal's objects: this machine's

	ON(Spawned) void Ready()                             // once it, and what was made with it, is made
	{
		if (Leader) Speed = Leader->Speed;
	}

	SIMULATE() void Move()                               // every tick, on every machine
	{
		AddActorWorldOffset(GetActorForwardVector() * Speed * Match::DeltaTime());
	}

	virtual void Tick(float DeltaSeconds) override       // Unreal's, every frame, this machine
	{
		Super::Tick(DeltaSeconds);
		Flash = FMath::Max(0.f, Flash - DeltaSeconds);
	}
};
```

## Which class to extend

Derive from `ASimulatedActor` in place of `AActor`, or from `USimulatedComponent` in place of `UActorComponent` for a part
several Actors share. Place the Actor in a level, spawn it from the match's code, or make a Blueprint of it for its mesh
and its values. A Blueprint can derive from **Simulated Actor** itself, with no C++: its **Simulated Tick** and other
simulated events run in the match, and every other graph is this machine's. Its variables may be of Structures and
Enumerations you made in the editor. What only Unreal has of one, as its texture or its sound, stays on this machine:
read it in **Event Tick** or a **(Local)** event.

The examples on these pages are headers with each method's body in the class, to read in one place. In your project a body
can go in the `.cpp` as usual. A header starts with its includes and ends them with its own generated one:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Enemy.generated.h"
```

Use a **Purr Body** component in place of Simulate Physics for a body the match moves (see [Physics](physics.md)).

## The match's and this machine's

- **The match's fields** are sent, rolled back and checked every tick, and are the same on every machine. Only the
  match's code changes them.
- **A member with no `UPROPERTY`** is this machine's: never sent, rolled back or checked. This machine's code reads and writes it.
- **This machine's code reads the match.** A plain script, the page or a `Tick` reads a simulated object's
  fields as this frame shows them, and changes nothing of the match: to change it, send a [command](commands.md). A
  floating-point field is read blended between the last tick and this one, as a moving object is shown gliding, so a
  timer going from 0.1 back to 60 reads the values between for a frame. What must show exactly goes in an integer
  field (whole seconds left), which isn't blended.

- **`UPROPERTY` is what makes a field the match's**, as it is what Unreal's own replication sees. Simulated code that reads
  a member without one is refused, with what to write. A `UPROPERTY` of a type the match can't hold (a mesh, a sound, a
  widget) is this machine's.
- **An Actor set in Details** (`UPROPERTY(EditAnywhere) TObjectPtr<ATargetPoint> Muzzle`, a `TArray` of them, one in a
  `USTRUCT`) is the match's too. It needs no class of yours: a Target Point, a mesh dragged in or a `BP_Lamp` comes into the
  match because simulated code reads a `UPROPERTY` set to it, with its place, its tags and its collision. Simulated code
  moves it, attaches it and destroys it as any other Actor (`Muzzle->GetActorLocation()`). What else its class has is this
  machine's, and `Cast<ASimulatedActor>` of it is null.
- **An Actor's own component** (`UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Muzzle`, an arrow, a camera, a mesh)
  is in the match with its place where simulated code names it: `Muzzle->GetComponentLocation()`, or `Door->Muzzle` from
  another Actor. Simulated code moves it too, and what collides on it moves along
  ([A part that moves](physics.md#a-part-that-moves)). What it shows is this machine's.
- **An Actor only `Tick` and other plain code name** stays this machine's, as does one spawned by plain code: a command
  sent one is refused with an error in the Output Log.
- **Simulated code has no static variables.** What belongs to the whole match goes on one Actor of the level.
- `IsOwner()` is this machine's answer, read in `Tick`, an `ON(..., Local)` method and plain C++, and refused in the
  match's code: compare `OwnerId` with a player there (see [Spawning](spawning.md)).
- **`Tick`, `BeginPlay` and what they call only show the match.** One that writes a match field, moves the Actor or calls a
  `SIMULATE`, `ON` or `COMMAND` method is refused at its line: send a [command](commands.md).

## Every tick

A `SIMULATE()` method runs every tick, on every machine, for every object of its class. Name it as you like. Within a
class, methods run in the order they're written; say otherwise where it matters:

```cpp
UCLASS()
class AWolf : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() float Hunger = 0;

	SIMULATE() void Move() { Hunger += Match::DeltaTime(); }
	SIMULATE(After = Move) void Bite() { }                 // after another method of this class
	SIMULATE(After = AEnemy::Move) void Chase() { }        // after every enemy's Move
	SIMULATE(Before = Stages::Tick) void Prep() { }        // before every other SIMULATE method
	SIMULATE(After = Stages::Tick) void Clamp() { }        // after every other SIMULATE method
	SIMULATE(After = Stages::Physics) void Land() { }      // after the physics step
	SIMULATE(After = Stages::Animation) void Aim() { }     // after the animator step, before the physics
};
```

A tick that changes a body or queries physics runs before the physics step. A tick that sets its animator runs
before the animator step. One that only reads its animator, or [where a bone is](animator.md#where-a-bone-is), runs after
it. One that [moves a bone](animator.md#move-a-bone) runs after it too, and before the physics step.
Ordering ticks against each other
keeps those defaults unless the order puts a tick on the other side of a step. One set to
run after every other tick runs after those that follow the physics step too. If it changes a body, it still
runs before that step, and skips the ticks after it.

The match's clock (its tick, the tick's length, pausing) is on `Match`: see
[The match clock, pausing and slow motion](time-scale.md).

## When it is made, and destroyed

Two events start an object. The first comes as it is made; the second once everything made with it (the scene's
objects, a prefab's parts) has had its first, so another object it names is ready. Then the object ticks until it is
destroyed.

| Moment | Mark |
|---|---|
| Everything made with it is ready | `ON(Spawned)` |
| Destroyed | `ON(Destroyed)` |

`BeginPlay` and `EndPlay` stay Unreal's, on this machine: they run as its Actor appears, with the match's values already set,
and as it goes. The constructor sets what the class starts with, as for any Actor.

The match itself starting, before any player joins, is `ON(Spawned)` of an Actor of the level.

## Methods with no mark

A method with no mark is a helper: it runs where it's called. What it does says who may call it:

| The helper | Who may call it |
|---|---|
| changes nothing and shows nothing: maths, a question about the match | both the match's code and this machine's |
| changes the match | the match's code |
| uses what only this machine has: the engine's objects, a label, a sound | this machine's code. It may read the match |

A helper that nothing calls yet is fine, whichever it is. It can call another object's methods through a reference (see
[Spawning](spawning.md)).

An error is where the two sides meet: at the call that crosses, or at the line that shows something in a helper that also
changes the match.

```cpp
void APurse::Refill() { Gold = 100; }                   // changes the match
void APurse::Flash() { Glow->SetVisibility(true); }     // uses what only this machine has

void APurse::Step()                                     // SIMULATE()
{
	Refill();
	Flash();                                            // PUE0006: mark Flash VIEW_CALL()
}

void APurse::Tick(float DeltaTime) { Refill(); }        // PUE0006: Tick is this machine's
void APurse::EndPlay(const EEndPlayReason::Type Reason) { Coins.Empty(); }  // PUE0006: write it in an ON(Destroyed) method

void APurse::Buy()
{
	Gold -= 5;
	Glow->SetVisibility(true);                          // PUE0006: Buy does both. Move this line to a VIEW_CALL()
}
```

To change the match from this machine's code, send a [command](commands.md). What an object
does as it goes belongs in the method that hears it destroyed ([When it is made, and destroyed](#when-it-is-made-and-destroyed)).

A method of a member component's is called through it, `Health->Heal(1)`.

## The types a field may have

- Numbers (`int32`, `float`, `uint8`, ...), `bool`, `FString` (see [Text](text.md)) and enums (`UENUM()`).
- `FVector`, `FVector2D`, `FRotator`, `FQuat`, `FIntVector`, `FLinearColor` and `FColor`, with their usual methods, and
  `FMath`'s functions. A `FVector` is rounded to 32-bit floats as it's kept in the match.
- `FPlayerID`, a player of the match (see [Spawning](spawning.md)).
- An Actor by a pointer: a simulated class, or `AActor`, `ATargetPoint` and any other for its place, tags and collision
  ([The match's and this machine's](#the-matchs-and-this-machines)). A simulated component by a pointer, a class to spawn by `TSubclassOf`, and a data asset (see [Read-only data assets](scriptable-objects.md)).
- `TArray`, `TMap` and `TSet` of those (see [Collections](collections.md)).
- Your own `USTRUCT()`s, kept as values, with their functions (see [Logic that several scripts share](modules.md)).
- `FMatchTask`, a method that waits, to stop it or wait for it (see [Coroutines](coroutines.md)).

Numbers are C++'s: `0.1` is a `double` and `0.1f` a `float`, and an `int32` goes round to the other end past 2147483647.
These differ:

| You write | C++ | The match |
|---|---|---|
| `V.X`, `V.Size()` and a sum of an `FVector`'s | a `double` | a `float`: about 7 digits. For more, keep the parts in `double` fields |
| `FMath::FInterpTo`, `SmoothStep`, `GridSnap`, `Wrap` and the `Interp` functions of a `double` | work in 64 bits | work in 32 bits. `Max`, `Min`, `Clamp`, `Lerp`, `Abs`, `Sqrt`, `Pow`, `Fmod`, the rounding and the angle functions keep a `double` |
| `5u`, `0xFF000000` | a `uint32`, with no sign | a mask, or a number to store: `Color & 0xFF000000`. Other sums of one are refused (`PUE0004`): write an `int64`, as `5LL` |

**A `const T&`** is another name of what it's made of, as in C++. Where the match would have to copy it (an argument, an item
of an array handed to a `T&`) and your code could tell, it is refused (`PUE0005`):

```cpp
void AHero::Heal(const int32& Amount) { Hp += Amount; Shield += Amount; }
Heal(Hp);                                     // PUE0005: Hp changes while Heal reads it as Amount
void AHero::Heal(int32 Amount) { ... }        // Take it by value
```

Two items of one array are taken for two: `Trade(Slots[A], Slots[B])` with `A` and `B` the same hands the method two copies of
that item, and the last one is kept.

**An `#if`** in simulated code takes one side on every machine, so it can ask only what all of them agree on: numbers, your
file's own `#define`s, `WITH_EDITOR` (0: the match has no editor) and `ENGINE_MAJOR_VERSION`. `PLATFORM_WINDOWS`,
`UE_BUILD_SHIPPING`, `DO_CHECK` and a macro of a header are refused (`PUE0002`): players' machines would play two matches. Use a
`UPROPERTY`, or write it in `Tick`.

Math is the match's own, bit for bit the same on every machine. Random numbers are the match's too: see
[Random numbers](random.md).

A simulated class can extend another (see [Inheritance](inheritance.md)), and the match's code can wait, in the
match's time, which stops while the match is paused (see [Coroutines](coroutines.md)).

## Code over many objects

What several kinds of Actors share is a `USimulatedComponent` with its own fields and its own simulated methods, which run
once for each Actor that has it. The Actor's methods read and change it as their own, and it reaches its Actor by
`GetOwner()`.

```cpp
UCLASS()
class UStunnable : public USimulatedComponent
{
	GENERATED_BODY()
public:
	UPROPERTY() float SecondsLeft = 0;
};

UCLASS()
class AGuard : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) float Speed = 300;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStunnable> Stun;

	AGuard() { Stun = CreateDefaultSubobject<UStunnable>(TEXT("Stun")); }

	SIMULATE(Before = Stages::Physics) void Recover()   // each guard, with its own part
	{
		Stun->SecondsLeft = FMath::Max(0.f, Stun->SecondsLeft - Match::DeltaTime());
	}
};
```

## Data with no object

### Reading a batch in a view

One view can draw every bullet. Ask for the component each frame to get the same blended values a view would
see. Copy a field into your own buffer for an instanced mesh, or read the batch once to build your own instance
data. Rows can move when entities spawn or disappear. Use the returned count for this frame.

Use the component and field names of the match: a class by its C++ name, a field by its own. This needs no Actor for each
one, so a component drawn by an Instanced Static Mesh can hide its Actors.

```cpp
// A plain Actor's: TArray<FVector3f> Positions, kept from frame to frame
UPurrMatch* Match = GetGameInstance()->GetSubsystem<UPurrMatch>();
const int32 Count = Match->CopyTo("AShip", "Heading", Positions);
Match->Read<FVector3f>("AShip", "Heading", [&](const auto& Rows)
{
	for (int32 I = 0; I < Rows.Num(); ++I) WriteInstance(I, Rows[I]);
});
```

In a Blueprint, **Copy Match Field** does it: choose the Class and the Field in its Details, a variable of the class (or of
a Component it has) or its Actor Location, Rotation or Transform. Values is an array for a Niagara system or an instanced
mesh, and two nodes of one class give their values in the same order.

A line the match can't run is refused before Play, at its line, with what to write instead.
