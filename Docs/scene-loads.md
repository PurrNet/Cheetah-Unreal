<!-- Written by the framework's docs tool from its shared page scene-loads.md: edit that page and write it again, not this file. -->

# Restarting, the next level, and scenes beside each other

Simulated code changes the match's scenes with the engine's own call: the level again, the next level, a scene loaded
beside the others and unloaded. A load is the match's: it happens on every machine at the same tick, at the end of
the tick that asked for it, so every player sees the same scenes. It is rolled back and replayed with the match like
anything else simulated code does.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Kismet/GameplayStatics.h"
#include "Simulated.h"
#include "Arena.generated.h"

UCLASS()
class AArena : public ASimulatedActor
{
	GENERATED_BODY()
public:
	// The level again: everything in it is where the level has it, and each player gets a body again
	COMMAND(WithSender) void Restart(FPlayerID Sender) { UGameplayStatics::OpenLevel(this, FName(*UGameplayStatics::GetCurrentLevelName(this))); }

	// The next level, by its name
	COMMAND(WithSender) void Next(FPlayerID Sender) { UGameplayStatics::OpenLevel(this, TEXT("Level2")); }
};
```

In a simulated graph they are the nodes **Open Level (by Name)** and **Open Level (by Object Reference)**, with the level typed or
chosen on the node. Wire **Get Current Level Name** to Level Name to open the same one again.

A packaged game has only the levels Unreal is told to package, and a name in code tells it nothing. Add each one to
**Project Settings > Packaging > List of maps to include in a packaged build**. Packaging says which one is missing.

## A scene loaded alone

Loading a scene by itself unloads every scene the match had loaded, and loads that one, a fresh copy, even where it is
the scene that was loaded:

- **Its objects are made again**, as the scene file has them, and hear `EarlySpawned` and `Spawned` as at the start.
- **What the old scene had goes with it**, including the objects spawned in it, such as the players' bodies. Their
  `Destroyed` handlers run.
- **The old scene's plain objects are gone before the new ones wake**, as when the engine loads a scene. A HUD or a
  music player that allows only one of itself finds none from the old scene.
- **Every player joins again.** The new scene's objects hear `PlayerJoined` once for each player in the match, in
  player order, at the start of the next tick, with `bRejoined`, the second parameter of an `ON(PlayerJoined)` method, false, since nobody left. So the spawner that gave
  each player a body when they joined gives them one in the new scene, and nothing else needs writing. An object that isn't in the new scene, such as one kept
  across loads, isn't told again.
- **The match goes on.** Its players, their connections, its time, its random numbers and the statics of your classes
  stay as they were. A static that should start over is set back by the code that starts the level.
- **The old scene's waits end**: a coroutine or an awaited function its objects started ends with them, as when the
  engine frees an object.

## Keeping an object across loads

`Match::Keep(this)` keeps an Actor when another level is opened. Unreal has no call of its own for this. The Actor leaves its level,
and the plugin spawns it in each level after. The copy the next level brings destroys itself:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Score.generated.h"

UCLASS()
class AScore : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Points = 0;
	UPROPERTY() bool bKept = false;

	ON(EarlySpawned) void Setup()
	{
		for (AScore* Other : Match::FindAll<AScore>())
		{
			if (Other == this || !Other->bKept) continue;
			Destroy(); // The next level's copy: the kept one is there
			return;
		}
		bKept = true;
		Match::Keep(this);
	}
};
```

What is attached to a kept Actor is kept with it. Keep an Actor that is attached to another, and the Output Log shows an error and
the Actor stays in its level: keep the one it's attached to, or detach it first. In a Blueprint it is the node **Match Keep**.

## Scenes beside each other

`LoadStreamLevel` loads a level beside the one the match is in, and `UnloadStreamLevel` lets it go. Nobody joins again for these.
Opening another level lets go of each level loaded this way.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Kismet/GameplayStatics.h"
#include "Simulated.h"
#include "Shop.generated.h"

UCLASS()
class AShop : public ASimulatedActor
{
	GENERATED_BODY()
public:
	COMMAND(WithSender) void Open(FPlayerID Sender) { UGameplayStatics::LoadStreamLevel(this, TEXT("ShopFloor"), true, false, FLatentActionInfo()); }

	COMMAND(WithSender) void Close(FPlayerID Sender) { UGameplayStatics::UnloadStreamLevel(this, TEXT("ShopFloor"), FLatentActionInfo(), false); }
};
```

The level needs nothing in the **Levels** panel. Unreal loads it in the background, and its Actors appear once it has: the match
never waits for that, and `bShouldBlockOnLoad` changes nothing.

## Waiting for a load

The match has the level whole at the end of the tick that asked for it. Wait for the next tick, and its Actors are there:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Kismet/GameplayStatics.h"
#include "Simulated.h"
#include "Door.generated.h"

UCLASS()
class ADoor : public ASimulatedActor
{
	GENERATED_BODY()
public:
	COMMAND(WithSender) void Enter(FPlayerID Sender) { Travel(); }

	FMatchTask Travel()
	{
		UGameplayStatics::LoadStreamLevel(this, TEXT("Cellar"), true, false, FLatentActionInfo());
		co_await Match::NextTick();
		// Cellar's Actors are there from here
	}
};
```

In a simulated graph, what is wired to **Load Stream Level** or **Unload Stream Level** runs once the match has the level's Actors
or has let them go.

## Naming a scene

A level is named as the Content Browser has it, `TEXT("Level2")`, or by its path, `TEXT("/Game/Maps/Level2")`, as in Unreal. Write the
name in the call: the build makes each level simulated code names a part of the match, so a name worked out as the game runs
is an error (`PUE0002`). Where the choice is the game's, write a call for each level. A name that isn't a level of the project
stops the build.

## Reading which scenes are loaded

`UGameplayStatics::GetCurrentLevelName(this)` is the level the match last opened (at first, the one it began in), the same on
every machine, and it goes back with a rollback. `Match::TimeSinceLevelLoad()` is the match's time since then, as
`Match::Time()` is the match's time. `GetStreamingLevel(...)->IsLevelLoaded()` says whether the match has a level beside it.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Engine/LevelStreaming.h"
#include "Kismet/GameplayStatics.h"
#include "Simulated.h"
#include "Waves.generated.h"

UCLASS()
class AWaves : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Wave = 0;

	SIMULATE() void Spawning()
	{
		if (UGameplayStatics::GetCurrentLevelName(this) != TEXT("Arena")) return;
		if (UGameplayStatics::GetStreamingLevel(this, TEXT("Shop"))->IsLevelLoaded()) return;    // the shop is open beside the arena
		Wave = 1 + int32(Match::TimeSinceLevelLoad() / 30);                                      // a wave each 30 seconds of this level
	}
};
```

What a level holds is found with `Match::FindAll<T>()`. The match can have a level a moment before Unreal shows it. A streamed
level's other members (`IsLevelVisible`) are this machine's: read them in `Tick`.

## What isn't written in simulated code

Opening or streaming a level in what this machine runs of a simulated class (`Tick`, `BeginPlay`, an `ON(..., Local)` method, a
`VIEW_CALL()`) is an error (`PUE0006`): it would take this machine alone out of the match. Do it in a `SIMULATE` or `ON` method, or
call a `COMMAND` that does.

A level opened by what isn't simulated, such as a menu's widget, the Player Controller or the Game Mode, is this machine's alone, and
it leaves the match ([A menu before the match](scenes.md#a-menu-before-the-match)).

`Match::Keep` is only for the match's own Actors. What should live on this machine from level to level is a Game Instance
Subsystem's, as in any Unreal game.
