# PurrNet Cheetah for Unreal

Your game's C++ or Blueprints run as a multiplayer match inside Unreal, with prediction and rollback done for you. You
write ordinary Actors, and mark what the match runs.

You need Unreal Engine 5.8 and, for C++, Visual Studio's C++ tools.

## Install

1. Put this folder in your project as `Plugins/Purr`.
2. Open the project. Unreal asks to build the plugin: say yes.
3. For C++, add `"Purr"` to `PublicDependencyModuleNames` in your module's `Build.cs`.

The first Play downloads `purr`, which builds your match, and waits for it.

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

void AGameStart::Join(FPlayerID Player)
{
	ARunner* One = Match::Spawn(Runner, GetActorLocation());
	One->GiveOwnership(Player); // Part of the spawn: it needs no null check
}
```

1. Build, and open the editor.
2. Make a Blueprint of `Runner` and give it a mesh, so you can see it.
3. Put a `GameStart` in the level and pick that Blueprint as its **Runner**.
4. Press **Play**.

## Play with others

From a button, in C++ or Blueprint, get the game instance's `PurrMatch` subsystem:

```cpp
UPurrMatch* Match = GetGameInstance()->GetSubsystem<UPurrMatch>();
Match->Open();               // lets others in: show them Match->GetRoom()
Match->Join(TEXT("CODE"));   // on a friend's machine
```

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
- What's wrong in your simulated code is in the Output Log, at the line of your C++.
- Before you release, set your project's key in **Project Settings > Plugins > PurrNet Cheetah**. Without one, matches go
  through a shared test relay.
