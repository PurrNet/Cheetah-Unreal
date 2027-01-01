<!-- Written by the framework's docs tool from its shared page dev.md: edit that page and write it again, not this file. -->

# Cheats and developer tools

The match's commands are in Unreal's own console, under `cheetah`. Press the **backquote** key (the one with **~** on a US
keyboard) in Play. Type `cheetah help` and press **Enter** to see the commands in this game. The match keeps running while you
type.

Unreal lists each command as you type `cheetah.`, with its arguments. **Tab** completes its name, and **Up** brings back the
lines you ran before.

## Open it with another key

Unreal's own setting has the keys that open its console: **Project Settings > Engine > Input > Console > Console Keys**.

The key that opens the console can't have a [shortcut](#save-a-shortcut).

## Look around

| Type | What you get |
|---|---|
| `cheetah help inspect` | How to call one command |
| `cheetah.calc (10 + 5) * 2` | The result, `30` |
| `cheetah.entities` | The current rows, stable IDs, components and which entities you own |
| `cheetah.inspect 0` | The fields of the entity in row 0. You can also use its `@` ID. |
| `cheetah.network` | Your player number, ping, verified and predicted ticks, and resync count |
| `cheetah.hash` | The current tick and world hash |

## Add a command

Mark a [command](commands.md) for development and it appears in `help` automatically. This one gives the
owner of a gun more ammo.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Gun.generated.h"

UCLASS()
class AGun : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Ammo = 6;

	// The match of a packaged game doesn't know this command. In Play, only the gun's owner may send it
	COMMAND(WithOwnership, Dev) void GiveAmmo(int32 Amount) { Ammo += Amount; }
};
```

Type `cheetah.GiveAmmo 5*6` to give yourself 30 rounds. To put that on a key, enter `cheetah.bind F6 GiveAmmo 30`.

In a Blueprint, tick **Dev** on a **Match Command**. It has the same line in the console.

If you own two guns, write the `@` ID of the one you mean after the amount: `cheetah.entities` lists them. A row number can
change as entities come and go. The ID stays with that gun.
If two commands share a name, use the full name printed by `help`.

Supply each argument in order. Quote text with spaces (`"red team"`), use `true` or `false` for a boolean,
a member name for an enum, and commas for a vector (`1,2,3`). The game supplies the sender. The command
goes through the same ownership checks and runs on a match tick just like a command sent by a button.

## Run a command on this machine

Use **Dev + Command + Local** for a camera, HUD or other tool that only affects this player. The console
calls the method immediately. It needs no sender, ownership or entity ID. It sends nothing to the server
and replay never calls it. Keep changes to gameplay in a match command.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Simulated.h"
#include "CameraTools.generated.h"

UCLASS()
class ACameraTools : public AActor
{
	GENERATED_BODY()
public:
	COMMAND(Dev, Local) UFUNCTION() void SetFov(float Degrees) { UGameplayStatics::GetPlayerCameraManager(this, 0)->SetFOV(Degrees); }
};
```

Place one `CameraTools` in the level. Try `cheetah.SetFov 30*2` or `cheetah.bind F7 SetFov 75`. A static `UFUNCTION()` works
without an Actor. In a Blueprint, tick **Dev** and **Local** on a **Match Command**.

Look for `[local]` in `help`. Instance commands need one live receiver. If several objects share the
same command, put it on a single controller that chooses the object.

The method returns nothing. Show what it did with `UE_LOG` or `GEngine->AddOnScreenDebugMessage`.

## Enter values and expressions

Numbers and individual vector components accept `+`, `-`, `*`, `/` and parentheses.
Group expressions containing spaces in parentheses, as in `(10 + 5)`. An integer argument needs a whole
result. A failed calculation sends nothing.

## Save a shortcut

Close the console and press **F6** to run the saved line. Assign any key from **F1** through **F12**.
Some keys may already be taken by the editor, browser or operating system. Choose another if the game
doesn't receive it.

- `cheetah.binds` lists your shortcuts.
- `cheetah.bind F6 network` replaces the previous F6 shortcut and shows connection details when pressed.
- `cheetah.unbind F6` removes it.

Shortcuts are saved locally for this game and survive a restart. They run only on a keypress. Match commands still
check ownership. A saved `@` ID may no longer exist in a new match. Omit the ID if you want to use whichever
single gun you own at the time.

## Which builds have the console

Play in the editor has them. A packaged game leaves out the simulated dev commands and the `cheetah` lines, whatever its build
configuration. A dedicated server has them when you build it **For Play in the Editor**.

Run the server and players with the same dev setting when the game has simulated dev commands.
A development dedicated server also accepts `help`, `calc`, `matches`, `network`, `inspect <match>` and `hash <match>`
on standard input. These only read the matches. Send player commands from a connected game.
