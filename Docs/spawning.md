<!-- Written by the framework's docs tool from its shared page spawning.md: edit that page and write it again, not this file. -->

# Spawning, owners and finding objects

The match's code makes and destroys the match's objects, the same on every machine. What it makes is in the match
from the end of the tick: every machine shows it from then on.

## An object for each player

When the host plays too, the match handles that player's join at the end of the first tick.
If a scene object increments `age` from zero every tick, its join handler already sees `1`.
A check for `age == 0` would skip the first player. For setup that should happen only once,
store a flag in the match and set it when you create the objects. A checkpoint keeps the flag
alongside those objects.

In Unity, the **Player Spawner** component does this without code: give it a player prefab and, if you like, spawn
points. In Godot, add a **PurrPlayerSpawner3D** node (**PurrPlayerSpawner2D** in a 2D game) to the main scene and drag
the player's `.tscn` into its **Player Scene**. Its **Spawn Points** can be `Marker3D` nodes. In Unreal, drag a **Purr
Player Spawner** into the level from **Place Actors > PurrNet Cheetah**. To do more than that, write your own.

In the Purr Player Spawner's Details:

- **Player Class**: what each player gets, a simulated class or a Blueprint of one. They own it.
- **Spawn Points**: where players appear, in turn. Drag each mark in the level; they move with the spawner. With none,
  players appear at the level's Player Starts, and with none of those, at the spawner.
- **Despawn On Leave** (on): a player's Actor is destroyed when they leave. Turn it off to keep it for them until they
  come back.

Hear each player join, make their object, and give it to them. A player who comes back, or who joins a match loaded
from a checkpoint, may still have theirs ([A player who comes back](events.md#a-player-who-comes-back)), so look for it
first:

```cpp
UCLASS()
class AArena : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TSubclassOf<AHero> HeroClass;    // a C++ class or a Blueprint of one, set in Details
	UPROPERTY() int32 Joined = 0;

	ON(PlayerJoined) void Join(FPlayerID Player)
	{
		for (AHero* Body : Match::FindAll<AHero>())
		{
			if (Body->OwnerId == Player) return;             // they still have theirs
		}

		AHero* Hero = Match::Spawn(HeroClass, FVector(Joined * 400, 0, 100));
		Hero->Number = Joined;                               // its values: the lines right after the Spawn
		Hero->GiveOwnership(Player);                         // its owner: their input steers it
		Joined++;
	}
};
```

`Match::Spawn` takes a `TSubclassOf` set in Details, or the C++ class itself (`Match::Spawn<ABullet>(At)`), where it goes and
how it's turned (`Match::Spawn<ABullet>(At, GetActorRotation())`), or an `FTransform`. A Blueprint graph spawns with
**Match Spawn**. A Blueprint's Details, and what a class's constructor sets, are what the Actor starts with.

For the rest of its run, the code that spawned an Actor can use it as any other: its fields, its methods, its place, its
owner, its body (`Puck->Body->SetPhysicsLinearVelocity(Aim * 1200)`) and its wheels, colliders and constraints. All of that
is part of the spawn. Its own `ON(EarlySpawned)` runs at the end of the tick, after those lines.

## Removing it when they leave

In the player's own script, every player object hears that a player left; the one they owned destroys itself:

```cpp
UCLASS()
class AHero : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Number = 0;

	ON(PlayerLeft) void Leave(FPlayerID Player)
	{
		if (OwnerId == Player) Destroy();
	}
};
```

`Destroy()` destroys it at the end of the tick, on every machine. Another object is destroyed the same way through a
reference to it, as an entity you hold is. This machine's code (a HUD, a `Tick`) doesn't destroy what the
match has: it sends a [command](commands.md) that does. For an explosion or a sound as it goes, hear its destroyed
event in a method marked `ON(Event, Local)` ([Events](events.md)).

What this machine's code destroys all the same is made again in the next frame, as the match still has it: the last one
is gone with what your code had put on it.

An Actor you placed in a level is made again from its class. What you set on it in Details and simulated code doesn't
read (a light's color, say) is the class's again.

`Other->Destroy()` destroys another Actor. What's [attached](#changing-the-parent) to one that's destroyed stays where it
is, as in Unreal. `SetLifeSpan(3)` and a class's **Initial Life Span** end an Actor in the match's time.

An Actor that physics or its character movement takes below the level's **Kill Z** (World Settings) is destroyed too. What
nothing moves stays. Override `FellOutOfWorld` for something else, like putting it back up:

```cpp
virtual void FellOutOfWorld(const UDamageType& Type) override
{
	SetActorLocation(Start);
}
```

A player whose pawn fell is still in the match, with no pawn until your code spawns one.

## Owners

Every simulated object can have an owner, one of the match's players. Input read in an object's tick is its owner's
(see [Input](input.md)); an object with no owner reads the host's. Its owner is also who may send its owner-only
commands ([Commands](commands.md)).

A player is the same player on every machine: the one a join or a leave names, an object's owner, a command's sender.
The match's code keeps one in a field and compares two; it doesn't count with one or make one, since what the network
calls a player is this machine's. This machine's code may read a player's number, to show "Player 2" or pick a color.
Whether this machine's player owns an object, `IsOwner()`, is this machine's answer: read it in a `Tick` and
plain code, and compare the owner with a player in the match's code.

```cpp
UCLASS()
class ARound : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FPlayerID Seeker;                            // the player who seeks
	UPROPERTY() bool bHasSeeker = false;

	ON(PlayerJoined) void Join(FPlayerID Player)
	{
		if (bHasSeeker) return;
		Seeker = Player;
		bHasSeeker = true;
	}
};
```

- `OwnerId` is the `FPlayerID` who owns it, `FPlayerID()` for nobody. `GiveOwnership(Player)` and `RemoveOwnership()` change
  it from the match's code.
- `IsOwner()` says whether this machine's player owns it, for `Tick`, a widget and any other code of yours.
- `OwnerId.Number` is the player's number, for this machine's code.

A Blueprint reads **Owner Id** and **Is Owner**, and gives an Actor with **Give Ownership**.

### Its children get the owner too

An owner given to an object is given to the simulated objects under it as well, at any depth: a player's hands, their
weapon, the turret on their tank. It's the same whether you give it as you spawn the object or later. So a child's own
simulated code reads that player's input too, with nothing to write.

- Giving the parent another owner gives it to every child, also to one you had given to somebody else. To have one
  child differ, give it its own owner after the parent's.
- Taking the parent's owner away takes it from the children of that same player. A child of another player keeps theirs.
- What you put under an owned object **later** keeps the owner it has, or none, also when you spawn it there. Give it
  one when you do, as when a player picks up a weapon.
- A child gets an owner if it has simulated code of its own. One that is only a model or a collider needs none.

Children here are the Actors [attached](#changing-the-parent) to it. To give each one its own owner instead, turn off
**Project Settings > Plugins > PurrNet Cheetah > Propagate Ownership** ([A game's settings](settings.md)).

### A player's own object

To get the Actor that stands for a player, look through its class for the one whose `OwnerId` is that player:

```cpp
UCLASS()
class AWalletPlayer : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Coins = 100;
};
```

The shop then takes the buyer's coins:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "WalletPlayer.h"
#include "Shop.generated.h"

UCLASS()
class AShop : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Sold = 0;

	COMMAND(WithSender) void Buy(FPlayerID Sender, int32 Price)
	{
		for (AWalletPlayer* Buyer : Match::FindAll<AWalletPlayer>())
		{
			if (Buyer->OwnerId != Sender) continue;
			if (Buyer->Coins >= Price)
			{
				Buyer->Coins -= Price;
				Sold++;
			}
			return;
		}
	}
};
```

A player takes or hands back an object by sending a command: see [Commands](commands.md).

## Finding objects, and other objects' fields

`Match::FindAll<T>()` gives every object of a class. A field of a simulated class's type names another object: read its
fields and call its methods through it, and test it first, as it may name nothing.

```cpp
UCLASS()
class ATarget : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) int32 Hp = 3;

	void Hurt(int32 By)
	{
		Hp -= By;
		if (Hp <= 0) Destroy();
	}
};

UCLASS()
class ATurret : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) float Reach = 800;

	SIMULATE() void Shoot()
	{
		ATarget* Target = nullptr;
		float Best = Reach;
		for (ATarget* T : Match::FindAll<ATarget>())
		{
			const float Away = FVector::Dist(T->GetActorLocation(), GetActorLocation());
			if (Away >= Best) continue;
			Best = Away;
			Target = T;
		}
		if (Target) Target->Hurt(1);                         // another Actor's method
	}
};
```

This machine's code finds them too, to show them:

In a widget, a HUD or `Tick`, `TActorIterator<ATarget>` and `UGameplayStatics::GetAllActorsOfClass` find them, as any other
Actors of the level.

Simulated code has Unreal's names too, in C++ and as Blueprint nodes: `TActorIterator`, `TActorRange`, `GetActorOfClass`,
`GetAllActorsOfClass`, `GetAllActorsWithTag` and `GetAllActorsOfClassWithTag`. They find what's in the match, in the match's
order, the same on every machine. An Actor's tags are asked, given and taken as anywhere in Unreal:

```cpp
UCLASS()
class ATorch : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Lit = 0;

	SIMULATE() void Spread()
	{
		TArray<AActor*> Dry;
		UGameplayStatics::GetAllActorsWithTag(this, TEXT("Dry"), Dry);
		for (AActor* One : Dry)
		{
			if (FVector::Dist(One->GetActorLocation(), GetActorLocation()) > 300) continue;
			One->Tags.Remove(TEXT("Dry"));
			One->Tags.AddUnique(TEXT("Burning"));          // on every machine, and in each one's Unreal
			Lit++;
		}
	}
};
```

The tags set in Details and in a class's constructor are there from the start. A tag your simulated code names costs one byte an
Actor. One it works out (`FName(*Text)`), or a loop over `Tags`, gives each simulated Actor its whole list of names, which is
slower to ask. An Actor that isn't simulated and that no simulated one points at is in no match, so no tag finds it there; the build warns of one with a tag that
simulated code asks for. In `Tick`, code of yours may give an Actor any tag simulated code doesn't name.

A `UPROPERTY` of a simulated class's type (`UPROPERTY() TObjectPtr<ATarget> Target;`) names another Actor on every machine.
It reads as `nullptr` once the Actor is gone, and `IsValid(Target)` is false. Any other pointer is this machine's.

A reference to an object that is gone, or that was never set, names nothing. A read through it gives zeros, a change
through it does nothing and the match goes on. While you develop, the line logs an error once that names the reference.
Test it first, and it says nothing:

```cpp
if (!IsValid(Target)) return;
Target->Hurt(1);
```

## Changing the parent

An object can be put under another, and taken out again. The parent changes at the end of the tick. Where the code has
just made one of the two, that code finds the one under the other at once.

```cpp
UCLASS()
class ASeat : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Riders = 0;
};

UCLASS()
class ARider : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TObjectPtr<ASeat> Seat;

	ON(Spawned) void Mount()
	{
		if (!Seat) return;
		AttachToActor(Seat, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		SetActorRelativeLocation(FVector(0, 0, 100));        // on the seat, from now on
	}
};
```

`KeepWorldTransform` keeps its place in the level, `KeepRelativeTransform` takes the place it has for one on the other, and
the two `SnapToTarget` rules put it at the other's own. After an attach that keeps its place in the level, set that place
(`SetActorLocation`); after the rest, the one on the other (`SetActorRelativeLocation`): the line that couldn't work is an
error. `DetachFromActor(FDetachmentTransformRules::KeepWorldTransform)` takes it off again.

`GetAttachParentActor()`, `GetAttachedActors(Found)` and `IsAttachedTo(Other)` read the result, and
`GetRootComponent()->GetRelativeLocation()` where it is on the other. An Actor attached to another in the level is attached
in the match. One whose Purr Body simulates physics is carried by nothing, as in Unreal: call `SetSimulatePhysics(false)`
before you attach it. A socket is this machine's, so attach a mesh to one in `Tick`.

## Teleporting

An object glides between ticks on screen. After moving one far away, call `TeleportTo(Location, Rotation)`, and it appears there instead of
sliding across the level:

```cpp
UCLASS()
class ACrate : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) FVector Home = FVector::ZeroVector;

	SIMULATE() void Fall()
	{
		if (GetActorLocation().Z > -1000) return;
		TeleportTo(Home, GetActorRotation());
	}
};
```

Use it for a respawn, a portal, wrapping round the level's edge. `Other->TeleportTo(...)` moves another Actor, and the
moves that take one accept Unreal's own `ETeleportType::TeleportPhysics`
(`SetActorLocation(At, false, nullptr, ETeleportType::TeleportPhysics)`). An Actor with a Purr Body arrives without pushing
what's between, and keeps its speed. What's attached to it and who stands on it arrive with it.
