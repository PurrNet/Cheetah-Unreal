# PurrNet Cheetah for Unreal

Your game's C++ or Blueprints run as a multiplayer match inside Unreal, with prediction and rollback done for you. You
write ordinary Actors, and mark what the match runs.

You need Unreal Engine 5.6 to 5.9 and its C++ build tools. On Windows, install **Game development with C++** in Visual Studio.

**Docs**: [purrnet.dev/docs/cheetah](https://purrnet.dev/docs/cheetah)

## Install with a coding agent

The steps under Install are clicks in the Unreal editor, which an agent can't do. The same install as file edits and
commands is at `https://purrnet.dev/api/mcp?engine=unreal`. Read that page before installing.

It needs no account. The address is also an [MCP server](https://purrnet.dev/docs/services/ai-assistants), for searching the docs.

## Install

1. Close the editor. Next to your `.uproject`, create a `Plugins` folder if needed.
2. Extract the [Cheetah plugin ZIP](https://github.com/PurrNet/Cheetah/releases/latest/download/purr-unreal-plugin.zip)
   into `Plugins`. Check that you have `Plugins/Purr/Purr.uplugin`.
3. Open the project and accept the prompt to rebuild the modules. Under **Edit > Plugins**, check that
   **PurrNet Cheetah** is enabled. Restart the editor if prompted.

For C++ code that uses Cheetah, add `PublicDependencyModuleNames.Add("Purr");` inside your game module's
`Build.cs` constructor and rebuild. The first Play downloads the compiler and builds your match.

If you prefer Git, use this command from the project directory in place of the ZIP.

```sh
git clone --depth 1 https://github.com/PurrNet/Cheetah-Unreal.git Plugins/Purr
```

## Optional sample

[Download Arena for Unreal](https://github.com/PurrNet/Cheetah/releases/latest/download/purr-unreal-arena.zip).
Extract it to a new folder, open `PurrArena.uproject` and press **Play**. The project includes Cheetah.

## Your first game

`Runner.h`, a player who moves with WASD:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Runner.generated.h"

UCLASS()
class ARunner : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) float Speed = 600;

	SIMULATE(WithOwner) void Move();
	ON(PlayerLeft) void Leave(FPlayerID Player);
};

UCLASS()
class AGameStart : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) TSubclassOf<ARunner> Runner;

	ON(PlayerJoined) void Join(FPlayerID Player);
};
```

`Runner.cpp`:

```cpp
#include "Runner.h"

void ARunner::Move()
{
	FVector Way = FVector(0, 0, 0);
	if (Input::IsKeyDown(EKeys::W)) Way.X += 1;
	if (Input::IsKeyDown(EKeys::S)) Way.X -= 1;
	if (Input::IsKeyDown(EKeys::D)) Way.Y += 1;
	if (Input::IsKeyDown(EKeys::A)) Way.Y -= 1;
	AddActorWorldOffset(Way.GetSafeNormal() * Speed * Match::DeltaTime());
}

void ARunner::Leave(FPlayerID Player)
{
	if (OwnerId == Player) Destroy();
}

void AGameStart::Join(FPlayerID Player)
{
	for (ARunner* Theirs : Match::FindAll<ARunner>())
	{
		if (Theirs->OwnerId == Player) return; // They came back, and still have it
	}

	ARunner* One = Match::Spawn(Runner, GetActorLocation());
	One->GiveOwnership(Player); // Part of the spawn: it needs no null check
}
```

1. Build, and open the editor.
2. Make a Blueprint of `Runner` and give it a mesh, so you can see it.
3. Put a `GameStart` in the level and pick that Blueprint as its **Runner**.
4. Press **Play**.

## Input of your own

What your own code works out, such as the way the camera looks, goes in a struct. Set it in `Tick`, and take it in the match:

```cpp
USTRUCT() struct FAim : public FMatchInput { GENERATED_BODY()  UPROPERTY() float Yaw = 0; };

Session::SetInput(Aim);                                     // in Tick: the last one set is sent every tick
SIMULATE(WithOwner) void Turn(const FAim& In) { Facing = In.Yaw; }   // the Actor's player's, on every machine
```

A game has one such struct. In a Blueprint, mark it `BlueprintType`, wire it to **Set Input** in Event Tick, and read it from
the **Simulated Tick (Aim)** node.

## Play with others

From a button, in C++ or Blueprint, get the game instance's `PurrMatch` subsystem:

```cpp
UPurrMatch* Match = GetGameInstance()->GetSubsystem<UPurrMatch>();
Match->Open();               // lets others in: show them Match->GetRoom()
Match->Join(TEXT("CODE"));   // on a friend's machine
```

Rooms have no host: whoever opened one can leave and the rest play on. In the editor they work with nothing to set up.

### Send a build to a friend

Package the game (**Platforms > Windows > Package Project**), zip the folder and send it. Everybody needs that same build:
open a room in yours and tell them its code. A packaged game's rooms need one of these, set before you package in
**Project Settings > Plugins > PurrNet Cheetah**:

- **To test today, with no account**, set **Hosting Mode** to **Player Hosted**. The match then runs on the machine that
  opened the room and ends when that player leaves.
- **For rooms with no host**, make a free project on [purrnet.dev](https://purrnet.dev) and paste its key in **Project Key**.
  Extract [the PurrNet plugin](https://github.com/PurrNet/Cheetah/releases/latest/download/purrnet-unreal-plugin.zip) into
  `Plugins` too, open the editor again, and sign in under **Tools > PurrNet > PurrNet Packages**. Packaging then registers
  each build with your project.

## Good to know

- A field with `UPROPERTY` is the match's, the same for everyone. One without is only this machine's.
- Change the match in `SIMULATE`, `ON` and `COMMAND` methods. `Tick` and `BeginPlay` only show it.
- A button changes the match with a command: `COMMAND(WithOwnership) void Jump();`, sent by
  `Runner->SendCommand<&ARunner::Jump>();`.
- In Play, type `cheetah help` in Unreal’s console. Add `Dev` to a match command to list it there.
  For a camera or HUD, declare `COMMAND(Dev, Local) UFUNCTION() void SetFov(float Value);` and implement
  it in ordinary C++. On a Blueprint **Match Command**, enable **Dev** and **Local** after a nonreplicated
  Custom Event. Leave **With Ownership** off and **Sender** disconnected. With one receiver in the world,
  `cheetah.SetFov 30*2` runs immediately. Save a shortcut with `cheetah.bind F6 SetFov 75`.
- For physics, add a **Purr Body** component instead of Simulate Physics.
- For a car, attach a **Purr Wheel** to its root where each wheel is, with the wheel's mesh under it. Then drive it from a
  `SIMULATE` method: `FrontLeft->SetSteerAngle(30);` and `RearLeft->SetDriveTorque(800);`.
- What's wrong in your simulated code is in the Output Log, at the line of your C++.
