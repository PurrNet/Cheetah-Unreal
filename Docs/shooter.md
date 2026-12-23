<!-- Written by the framework's docs tool from its shared page shooter.md: edit that page and write it again, not this file. -->

# A whole small game: an arena shooter

> **Partly built in Unreal** (Canonical Arena demo & starter project): Cheetah-Unreal ships the C++ arena with the plugins. There is no Blueprint version of the demo.

> **Partly built in Unreal** (Deterministic 3D physics (Box3D)): Bodies, simple collision with its channels, which code changes as the match runs, scenery, Landscapes, a level's Physics Constraints and the break of one heard, touches, and line, sphere, box and capsule traces by channel or kind of object and overlaps (notes/unreal/traces.md), of the match as a player saw it too (notes/unreal/rewind.md); complex collision on simulated Actors, a Landscape's holes, and a constraint's motors or one in a class that code spawns are not built.

Players who move with WASD, shoot with Space, take 3 hits and come back at their spawn point, a score for each, a
HUD and a burst of particles where a shot lands. Four scripts and a scene. Each part says which rule of simulated
code it shows. [Testing it](testing.md) plays it in a test.

## The player

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "ArenaPlayer.generated.h"

class AProjectile;

UCLASS()
class AArenaPlayer : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) float Speed = 600;
	UPROPERTY(EditAnywhere) TSubclassOf<AProjectile> ProjectileClass;
	UPROPERTY() int32 Health = 3;
	UPROPERTY() int32 Score = 0;
	UPROPERTY() FVector Facing = FVector::ForwardVector;
	UPROPERTY() FVector SpawnPoint = FVector::ZeroVector;
	UPROPERTY() FPlayerID Player;

	// Where it was made (by the Spawner, or placed in a level): where it comes back to
	ON(EarlySpawned) void Begin()
	{
		SpawnPoint = GetActorLocation();
	}

	// Once a tick, on every machine, for the player who owns this Actor, with their keys
	SIMULATE(WithOwner) void Control();

	// Called by a projectile that hit this player, inside the tick: whether the hit knocked it out
	bool TakeHit()
	{
		Health -= 1;
		return Health == 0;
	}

	// Once a tick, for every player, owned or not: back to the spawn point at 0 health
	SIMULATE() void Respawn()
	{
		if (Health > 0) return;
		Health = 3;
		TeleportTo(SpawnPoint, GetActorRotation()); // Shown there at once, not gliding across the arena
	}
};
```

It makes projectiles, and they hit it. As in any Unreal project, the header that would include the other's says
`class AProjectile;`, and what needs the class whole goes in the `.cpp`:

```cpp
#include "ArenaPlayer.h"

#include "Projectile.h"

void AArenaPlayer::Control()
{
	FVector Way = FVector::ZeroVector;
	if (Input::IsKeyDown(EKeys::W)) Way.X += 1;
	if (Input::IsKeyDown(EKeys::S)) Way.X -= 1;
	if (Input::IsKeyDown(EKeys::D)) Way.Y += 1;
	if (Input::IsKeyDown(EKeys::A)) Way.Y -= 1;
	if (!Way.IsZero())
	{
		Facing = Way.GetSafeNormal();
		AddActorWorldOffset(Facing * Speed * Match::DeltaTime());
	}

	if (Input::WasKeyJustPressed(EKeys::SpaceBar))
	{
		AProjectile* Shot = Match::Spawn(ProjectileClass, GetActorLocation() + Facing * 100);
		Shot->Direction = Facing;
		Shot->Shooter = this;
	}
}
```

- **Every field is the match's**: health, score, where it faces. They are the same on every machine and rolled back
  with the match.
- **An object is shown gliding** from where it was to where the match has it, between ticks. A jump (a respawn, a
  teleport) is shown at once with `TeleportTo(Location, Rotation)`.

- **A method like `TakeHit`** is plain C++ that a simulated method calls: it changes the match, inside the tick. A
  widget or a `Tick` that wants to change the match sends a [command](commands.md) instead.
- **`WithOwner`** runs `Control` only for an Actor a player owns, with that player's keys: on every machine, whoever
  owns it. `Input::` is that player's input, not this keyboard's.

## The shot

```cpp
#pragma once

#include "CoreMinimal.h"
#include "ArenaPlayer.h"
#include "Kismet/GameplayStatics.h"
#include "Projectile.generated.h"

UCLASS()
class AProjectile : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) float Speed = 1200;
	UPROPERTY(EditAnywhere) TObjectPtr<UParticleSystem> HitEffect; // Only shown, never part of the match
	UPROPERTY() float Age = 0;
	UPROPERTY() FVector Direction = FVector::ForwardVector;
	UPROPERTY() TObjectPtr<AArenaPlayer> Shooter;

	SIMULATE() void Fly()
	{
		const FVector From = GetActorLocation();
		const FVector Step = Direction * Speed * Match::DeltaTime();
		FHitResult Hit;
		if (Match::SphereTrace(Hit, From, From + Step, 20))
		{
			AArenaPlayer* Target = Cast<AArenaPlayer>(Hit.GetActor());
			if (Target && Target != Shooter && Target->TakeHit() && Shooter) Shooter->Score += 1;
			ShowHit(Hit.ImpactPoint);
			Destroy();
			return;
		}

		AddActorWorldOffset(Step);
		Age += Match::DeltaTime();
		if (Age >= 2) Destroy();
	}

	VIEW_CALL() UFUNCTION() void ShowHit(const FVector& At)
	{
		UGameplayStatics::SpawnEmitterAtLocation(this, HitEffect, At);
	}
};
```

- **A `VIEW_CALL()` method** is what only this machine shows: each machine makes the particles once, after the tick has
  run there. What the lambda reads of the match (`point`) is copied at that line. See [Effects](effects.md).
- **`Destroy()`** takes the shot out of the match on every machine.

- **Traces** see the match's collision where the match has it: the players' here, whose Actors are Movable, and the level's
  floor and walls. A shape is met where its Collision Presets block the trace's channel, Visibility if none is given. The rest
  is in [Physics](physics.md).

## Making a player for each person

```cpp
#pragma once

#include "CoreMinimal.h"
#include "ArenaPlayer.h"
#include "Spawner.generated.h"

UCLASS()
class ASpawner : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) TSubclassOf<AArenaPlayer> PlayerClass;
	UPROPERTY(EditAnywhere) TArray<FVector> SpawnPoints = { FVector(-600, -600, 100), FVector(600, 600, 100), FVector(-600, 600, 100), FVector(600, -600, 100) };
	UPROPERTY() int32 Joined = 0;

	ON(PlayerJoined) void Join(FPlayerID Player)
	{
		AArenaPlayer* Body = Match::Spawn(PlayerClass, SpawnPoints[Joined % SpawnPoints.Num()]);
		Body->Player = Player;
		Body->GiveOwnership(Player);
		Joined++;
	}

	ON(PlayerLeft) void Leave(FPlayerID Player)
	{
		for (AArenaPlayer* Body : Match::FindAll<AArenaPlayer>())
		{
			if (Body->Player == Player) Body->Destroy();
		}
	}
};
```

- **A player joining is an event of the match**: its handler runs on every machine as someone joins, the host too, as
  Play starts.
- **`GiveOwnership(Player)`** makes the new player theirs: the player's tick then runs with their input.
- **`Match::FindAll<T>()`** is every player in the match, in the same order on every machine.

## The HUD

```cpp
#pragma once

#include "CoreMinimal.h"
#include "ArenaPlayer.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "ScoreHud.generated.h"

UCLASS()
class AScoreHud : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override
	{
		Super::DrawHUD();
		float Y = 20;
		for (const AArenaPlayer* One : TActorRange<AArenaPlayer>(GetWorld()))
		{
			DrawText(FString::Printf(TEXT("Player %d: %d"), One->Player.Number, One->Score), FLinearColor::White, 20, Y, nullptr, 2);
			if (One->IsOwner()) DrawText(FString::Printf(TEXT("Health: %d"), One->Health), FLinearColor::White, 400, 20, nullptr, 2);
			Y += 40;
		}
	}
};
```

Plain code reads the match's objects as this frame shows them, and changes nothing of the match. `IsOwner()` is
true for the player this machine steers.

## The scene

Build the project, then in the editor:

1. **The shot**: a Blueprint class of **Projectile**, with a **Sphere** component scaled to 0.4, its **Collision Presets**
   NoCollision (it traces for hits itself). Set **Hit Effect** to a short particle system, not looping.
2. **The player**: a Blueprint class of **Arena Player**, with a **Cylinder** component, its **Collision Presets**
   BlockAllDynamic. Set **Projectile Class** to the shot's Blueprint.
3. **The arena**: a level with a floor, a light and a **Camera Actor** looking down on it, its **Auto Activate for Player** set
   to Player 0. Drag in a **Spawner**, and set its **Player Class** to the player's Blueprint.
4. **The HUD**: a Game Mode Blueprint with **HUD Class** Score Hud and **Default Pawn Class** None, set as the level's
   **GameMode Override** in World Settings.
5. Save the level and press Play: you are a cylinder, WASD moves it and Space shoots. Others join as
   [Getting started](getting-started.md) says.
