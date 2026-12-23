<!-- Written by the framework's docs tool from its shared page getting-started.md: edit that page and write it again, not this file. -->

# Your first game

> **Partly built in Unreal** (Editor / bundler live build & diagnostics): Play builds and runs the match, and the PurrNet Packages window installs the plugin; inspectors and file templates are not built.

> **Partly built in Unreal** (PurrLay relay networking & project key): Open, join and leave through PurrLay with the project key work, joining by address, and Consensus rooms with builds registered by the editor and by packaging (run in Unreal on Linux). The machine that hosts kicks, bans and ends the match (notes/unreal/session.md). A transport of the host's is not built.

A cube for each player, moved with the arrow keys, played by two people. It takes two scripts and about ten minutes.
Every page is listed in [index.md](index.md).

You need Unreal Engine 5.8 and its C++ build tools (on Windows, Visual Studio with **Game development with C++**), and a
C++ project: **Tools > New C++ Class** turns a Blueprint project into one. This guide uses C++. A Blueprint can be
simulated too, with the same words ([Simulated scripts](scripts.md)).

## 1. Install

1. Close the editor. Beside your `.uproject`, make a `Plugins` folder if there is none.
2. Extract [the plugin's zip](https://github.com/PurrNet/Cheetah/releases/latest/download/purr-unreal-plugin.zip) into it.
   You now have `Plugins/Purr/Purr.uplugin`.
3. In your game module's `Build.cs`, add a line to the constructor: `PublicDependencyModuleNames.Add("Purr");`
4. Open the project and accept to rebuild its modules. Under **Edit > Plugins**, **PurrNet Cheetah** is ticked.

With git instead of the zip, from the project's folder:

```sh
git clone --depth 1 https://github.com/PurrNet/Cheetah-Unreal.git Plugins/Purr
```

The first build downloads `purr`, the program that builds your game, at the version that fits (about 70 MB).
The editor's status bar shows how far it is, and Play waits until it is there.

## 2. Write a simulated script

A player who moves with the arrow keys.

In the editor, open **Tools > New C++ Class**, press **All Classes**, pick **SimulatedActor**, and name the class `Mover`.
Give `Mover.h` this text, and leave only the line `#include "Mover.h"` in `Mover.cpp`:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Mover.generated.h"

UCLASS()
class AMover : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) float Speed = 500;

	// Once a tick, on every machine, with the input of the player who owns this Actor
	SIMULATE(WithOwner) void Move()
	{
		FVector Way = FVector::ZeroVector;
		if (Input::IsKeyDown(EKeys::Up)) Way.X += 1;
		if (Input::IsKeyDown(EKeys::Down)) Way.X -= 1;
		if (Input::IsKeyDown(EKeys::Right)) Way.Y += 1;
		if (Input::IsKeyDown(EKeys::Left)) Way.Y -= 1;
		AddActorWorldOffset(Way.GetSafeNormal() * Speed * Match::DeltaTime());
	}
};
```

A class that derives from `ASimulatedActor` is part of the match. The server is in charge of it, your own moves show at once, and every
machine ends up with the same result.

Something has to make a player for each person who joins.

Make another class the same way, named `Spawner`, with this in `Spawner.h`:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Mover.h"
#include "Spawner.generated.h"

UCLASS()
class ASpawner : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) TSubclassOf<AMover> PlayerClass;
	UPROPERTY() int32 Joined = 0;

	ON(PlayerJoined) void Join(FPlayerID Player)
	{
		AMover* Mover = Match::Spawn(PlayerClass, FVector(0, Joined * 200, 50));
		// Set any initial fields here, before giving ownership
		Mover->GiveOwnership(Player); // Their input steers it
		Joined++;
	}
};
```

Fields are the match's state. They are the same on every machine, rolled back with the match and checked each tick.

Those are the ones with `UPROPERTY`. `Match::DeltaTime()` in a simulated method is the tick's length.

## 3. Set up the level

1. Close the editor, build the project in your C++ editor, and open it again. A new class with `UPROPERTY`s needs that.
2. **The player**: make a Blueprint Class of `Mover` (**Add > Blueprint Class > All Classes > Mover**) named `BP_Mover`.
   Add a **Cube** component, so there is something to see. Compile and save.
3. **The level**: drag `Spawner` in from the Content Browser's **C++ Classes**, and set its **Player Class** to `BP_Mover`.
4. Add a **Camera Actor** at (-800, 0, 800), turned down by 45 degrees (Pitch -45), and set its **Auto Activate for Player**
   to **Player 0**, so the view holds still while you move.
5. Save the level.

## 4. Press Play

Press **Play**. Your cube is in the middle and the arrow keys move it. You are playing a match alone, as its host.

Play builds the game from your C++ and that level first, and a dialog shows where that takes over half a second. If a line has a
mistake, Play ends, and the **Output Log** has it at the line of your C++.

## 5. Play with someone

Make a **Widget Blueprint** named `WBP_Menu`, with two Buttons, an Editable Text Box and a Text, and add it to the viewport
from the level's Blueprint (**Create Widget**, **Add to Viewport**, and **Set Show Mouse Cursor** on the Player Controller).
In its graph, get the game instance's **Purr Match** subsystem:

- **Host**'s On Clicked calls **Open**.
- **Join**'s On Clicked calls **Join**, with the box's text as its **Code**.
- **Event Tick** sets the Text to **Get Room**: the room's code, empty until the room is open.

In C++ they are the same calls, from a widget or any other code of yours:

```cpp
UPurrMatch* Match = GetGameInstance()->GetSubsystem<UPurrMatch>(); // #include "PurrMatch.h"
Match->Open();                                                     // the Host button: opens a room on PurrNet's relay
Match->Join(Code->GetText().ToString());                           // the Join button: with the code the host's screen shows
Line->SetText(FText::FromString(Match->GetRoom()));                // each frame
```

It isn't simulated code, so it isn't part of the match: it runs on this machine alone.

1. Press Play once, so the match of this level is built. Stop.
2. Beside the Play button, open the menu and pick **Standalone Game** twice. Two windows open, each playing its own match.
3. In one, press **Host**. After a moment it shows a room code.
4. In the other, type the code and press **Join**. Both windows now show two cubes.

The same works between two computers anywhere: the room is on PurrNet's relay, so nobody opens a port. Both machines
need the same build of the game. A Join from another is refused with a sentence that says so.

**To play with friends**, package the game (**Platforms > Windows > Package Project**), zip the folder and send it: everybody
needs that same build. A packaged game's rooms need a free PurrNet project, linked before you package it under **Tools >
PurrNet > PurrNet Packages**. To try it with no account, set **Project Settings > Plugins > PurrNet Cheetah > Hosting Mode**
to **Player Hosted**. [Where a match is played](network.md) has both.

## Before you write more

- **Simulated code changes only the match.** What only this machine shows (an animation, a sound, particles, UI) goes
  in a `Tick`, which runs every frame, or once from inside a simulated method
  ([What only this machine shows](views.md)).
- **A member with no `UPROPERTY` is this machine's own.** It isn't sent, rolled back or checked. Every other field is the
  match's ([Simulated scripts](scripts.md)).
- **Plain scripts read the match and change nothing of it.** A HUD reads a simulated object's public fields as this
  frame shows them; to change something it sends a command ([Commands](commands.md)).
- **`Tick` and `BeginPlay` are Unreal's own.** They run on this machine and show the match: writing a match field there is
  an error that says so.
- **What a `Match::Spawn` made gets its values on the lines right after it**: its fields, its scale and its owner
  ([Spawning](spawning.md)).
- **Lengths are centimeters and angles degrees**, X is forward and Z up, as everywhere in Unreal.
- **Errors say what to write.** A line simulated code can't run is refused with the fix, at its line.

## Next steps

- [Simulated scripts](scripts.md): what a simulated class or Blueprint may hold and do.
- [Physics](physics.md): bodies that fall and collide.
- [A whole small game](shooter.md): players, shots, hits, a score, a HUD and effects.
