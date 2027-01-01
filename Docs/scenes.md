<!-- Written by the framework's docs tool from its shared page scenes.md: edit that page and write it again, not this file. -->

# Which scenes a match plays

A scene with simulated objects in it is one of the match's scenes: every machine has the same ones loaded, and their
simulated objects are the match's, placed as the scene places them, with the values you gave them in the Inspector.

- **The level you press Play in** is the match's, once [something starts it](network.md#what-starts-a-match): its simulated
  Actors, and its plain collision (static meshes, brushes, a Landscape), which needs no class of yours. Press Play in any
  level that has a simulated Actor.
- **An Actor a simulated one points at** comes with them, whatever its class: a Target Point or a mesh set in a `UPROPERTY`
  that simulated code reads ([Scripts](scripts.md#the-matchs-and-this-machines)). What's attached to it goes with it, collision and all.
- **A packaged game**'s match has the level it opens. A level with no simulated Actor (a menu) has no match: it starts with
  the level the menu opens. See [A menu before the match](#a-menu-before-the-match).
- **A level simulated code opens** (`UGameplayStatics::OpenLevel`) is the match's: opened on every machine at one tick, and
  the match goes on ([Restarting, the next level, and scenes beside each other](scene-loads.md)).
- **What simulated code spawns** (a `TSubclassOf` set in Details) is read too: a Blueprint's values are its Details, and
  its components come with it (see [Spawning](spawning.md)).
- **A World Partition** is in the match whole, whichever regions you have loaded in the editor and whatever streams in as
  you play. Simulated Actors in it are always loaded (**Is Spatially Loaded** is off), and one on a Data Layer that isn't
  activated as the level opens is left out, which a warning says: spawn that one with `Match::Spawn` instead.
- **Level Instances** hold simulated Actors as any level does, and one level shown twice has two of each.

## A menu before the match

A game can open in a menu, a level with no simulated Actor. To play alone, start a match and open a level as in any Unreal
game: the match starts with that level. To play with others, name the level as you open or join a match:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"
#include "Kismet/GameplayStatics.h"
#include "PurrMatch.h"
#include "TitleWidget.generated.h"

UCLASS()
class UTitleWidget : public UUserWidget
{
	GENERATED_BODY()

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> Line;

	UPurrMatch* Match() const { return GetGameInstance()->GetSubsystem<UPurrMatch>(); }

	FPurrSessionDone Say()
	{
		return FPurrSessionDone::CreateWeakLambda(this, [this](const FPurrSessionResult& Result)
		{
			if (!Result.bOk) Line->SetText(FText::FromString(Result.Message));
		});
	}

public:
	UFUNCTION(BlueprintCallable) void Play()                                                            // a match of this machine's own
	{
		Match()->Start();
		UGameplayStatics::OpenLevel(this, TEXT("Race"));
	}
	UFUNCTION(BlueprintCallable) void Host() { Match()->Open(TEXT("Race"), Say()); }                    // others can join
	UFUNCTION(BlueprintCallable) void Join(const FString& Code) { Match()->Join(Code, TEXT("Race"), Say()); }    // the host's match
};
```

In Blueprint, set the **Level** pin of **Join Match**, **Open Match** or **Connect To Match**.

- **Opening a level starts no match by itself**, unless the [start flags](network.md#what-starts-a-match) name this game. A call
  like the ones above comes before them, so the menu decides.
- **The menu stays until this machine is in the match.** Then the level opens. If it fails, the player is still in the menu,
  and `Message` says why ([Know how a join went](network.md#know-how-a-join-went)).
- **Without a level**, open it yourself on the next line: `Match()->Join(Code)`, then `UGameplayStatics::OpenLevel(this,
  TEXT("Race"))`. The call waits for the level, and the match starts there, already joined. If joining fails, the player is in
  the level by then. `Leave` takes the call back.
- **To go back to the menu**, leave the match, then open it: `Match()->Leave()`, then `OpenLevel`.

## Starting over

A restart loads the level again, as the engine does: every object of the scene is made again where the scene has it,
what was spawned in it goes, and each player joins the new scene, whose spawner gives them a body. The whole of it,
and the next level: [Restarting, the next level, and scenes beside each other](scene-loads.md).

`UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this)))` in a `COMMAND` or any simulated
method. An Actor kept with `Match::Keep` stays.

A round that puts only some objects back can still do it in place: an event every object hears, and each one puts
itself back.

```cpp
USTRUCT()
struct FRestarted : public FMatchEvent
{
	GENERATED_BODY()
};

UCLASS()
class ACrate : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FVector Home = FVector::ZeroVector;

	ON(EarlySpawned) void Setup() { Home = GetActorLocation(); }

	ON(Restarted) void Again()
	{
		TeleportTo(Home, GetActorRotation());   // shown there at once
	}
};
```

Whoever ends the round sends it to each one:

```cpp
for (ACrate* Crate : Match::FindAll<ACrate>()) Crate->Send(FRestarted{});
```

For an Actor with a **Purr Body** that simulates, stop it as it's put back, by `Body->SetPhysicsLinearVelocity(FVector::ZeroVector)`
and `Body->SetPhysicsAngularVelocityInDegrees(FVector::ZeroVector)`. `TeleportTo` and a move with
`ETeleportType::TeleportPhysics` show it there in the next frame, never at the old place first. A plain
`SetActorLocation` glides there.

## Putting an object under another

Changing an object's parent works in simulated code as it does in the engine, for an object of the scene, a part of
one, or one the match spawned. The engine's hierarchy follows on every machine: the object is under its new parent,
moves with it, and is off while it is off.

```cpp
UCLASS()
class AHand : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<ACrate> Held;

	COMMAND(WithOwnership) void Take(ACrate* Crate)
	{
		if (!Crate || Held) return;
		Held = Crate;
		Crate->AttachToActor(this, FAttachmentTransformRules::SnapToTargetNotIncludingScale);   // on the hand...
		Crate->SetActorRelativeLocation(FVector(100, 0, 100));                                  // ...here
	}

	COMMAND(WithOwnership) void Drop()
	{
		if (!Held) return;
		Held->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);   // stays where it is in the level
		Held = nullptr;
	}
};
```

- **`KeepWorldTransform` keeps the Actor's place in the level**, **`KeepRelativeTransform` takes its place for one on the
  parent**, and the two `SnapToTarget` rules put it at the parent's own, as in Unreal. `GetAttachParentActor()`,
  `GetAttachedActors(Found)` and `IsAttachedTo(Other)` read the hierarchy.
- An Actor attached in the level's Outliner starts the match so. A socket's or a bone's name is refused: the match has no
  sockets, so set the place with `SetActorRelativeLocation`, or attach the mesh alone, in `Tick`.

- **The parent changes as the tick ends.** Code later in the same tick still finds the object under its old parent.
- **To set a local place with the parent, change the parent keeping the local place first.** Otherwise the local
  place is worked out from the world's as the tick ends, which would undo a local position or rotation written after
  it.

- **An object that isn't simulated counts as a parent too, as in your engine**: what is under it has its local place on it.
  The match has it where your scene does. Code outside the simulation that moves it changes nothing in the match, only what is
  seen of the objects on it.

- `GetAttachParentActor()` gives the nearest simulated Actor above, past any that isn't, and null where there is none. An Actor
  that isn't simulated is in the match, and is given, where a `UPROPERTY` that simulated code reads points at it.
- `SetActorRelativeLocation` after an attach with `KeepWorldTransform`, and `SetActorLocation` after one of the others, is an
  error (PUE0010) at that line.
- **Destroying a parent leaves what is on it where it is**, as in Unreal. Destroy those too for what should go with it.
