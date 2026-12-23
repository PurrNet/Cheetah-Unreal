<!-- Written by the framework's docs tool from its shared page time-scale.md: edit that page and write it again, not this file. -->

# The match clock, pausing and slow motion

Simulated code reads the **match's own clock** on `Match`: every machine sees the same tick, the same tick length,
and the same match time. Setting the match's time scale to `0` pauses the match on every machine, `1` resumes it,
and a value between `0` and `1` slows it down. Like any simulated field, the match's scale is rolled back and
replayed with the match, kept in snapshots, and checked every tick.

**A stalled host can lose match time.** The server runs at most eight ticks per update, including
in solo play. At 60 ticks per second, a 600 ms stall makes about 36 ticks due. The host can run
eight and discard the remaining 28 ticks of elapsed time. If only a guest stalls, the host keeps
running and the guest can catch up. Measure movement against match ticks when testing a stall.

A guest may have predicted movement past the pause tick. Its displayed position can ease back
toward the paused position over several frames. Check the simulated position at confirmed ticks
to test whether motion stopped. Measure the displayed position separately to test smoothing.

**Unreal's own time dilation is a separate value.** `SetGlobalTimeDilation` and `SetGamePaused` change this machine's Unreal
alone, and the match never reads them. In simulated code they and `GetWorldDeltaSeconds` are refused (`PUE0002`): the error
says which `Match::` call to write.

## Pausing, slow motion and reading the clock

A pause or slow-motion button sends a command so every machine changes the scale on the same tick. Once any simulated
code in the game writes the scale, the match tracks scaled time, scaled delta, fixed-step time and unscaled clocks; a
game that never writes the scale pays nothing for it.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "MatchClock.generated.h"

UCLASS()
class AMatchClock : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() float Step = 0;
	UPROPERTY() float FixedStep = 0;
	UPROPERTY() float Now = 0;
	UPROPERTY() float FixedNow = 0;
	UPROPERTY() float UnscaledStep = 0;
	UPROPERTY() float UnscaledNow = 0;
	UPROPERTY() float RawDt = 0;
	UPROPERTY() float RawT = 0;
	UPROPERTY() float Scale = 1;
	UPROPERTY() int32 Ticks = 0;

	COMMAND(WithSender) void Pause(FPlayerID Sender) { Match::SetTimeScale(0); }
	COMMAND(WithSender) void Slow(FPlayerID Sender) { Match::SetTimeScale(0.5f); }
	COMMAND(WithSender) void Resume(FPlayerID Sender) { Match::SetTimeScale(1); }

	SIMULATE() void Sample()
	{
		Step = Match::DeltaTime();
		FixedStep = Match::FixedDeltaTime();
		Now = Match::Time();
		FixedNow = Match::FixedTime();
		UnscaledStep = Match::UnscaledDeltaTime();
		UnscaledNow = Match::UnscaledTime();
		Scale = Match::TimeScale();
		Ticks = Match::Tick();
		RawDt = Match::Dt();
		RawT = Match::T();
	}
};
```

## Clock members

Every engine has the same ten members on `Match`, in its own casing.

`Match::TimeSinceLevelLoad()`, the match's time since its level last changed, is in [Scene loads](scene-loads.md).

| Member | Type | Meaning |
|---|---|---|
| `Match::DeltaTime()` | `float` | Tick length times the time scale (0 while paused; whole step length in physics touch handlers) |
| `Match::FixedDeltaTime()` | `float` | Length of a tick (and fixed step) in seconds, whatever the time scale is |
| `Match::Time()` | `float` | Match time in seconds, scaled by the time scale (`FixedTime()` in physics touch handlers) |
| `Match::FixedTime()` | `float` | Match time at the last fixed step in seconds |
| `Match::UnscaledDeltaTime()` | `float` | Unscaled tick length in seconds |
| `Match::UnscaledTime()` | `float` | Unscaled match time in seconds |
| `Match::TimeScale()`, `Match::SetTimeScale(Scale)` | `float` | The match's time scale (`0` pauses, `1` is full speed, `0..1` slows; `1` when never set) |
| `Match::Tick()` | `int32` | Current tick number, counting from `0` |
| `Match::Dt()` | `float` | Raw length of a tick in seconds (unscaled) |
| `Match::T()` | `float` | Raw seconds since the match started (unscaled) |

In Blueprint they are the nodes under **Cheetah > Match**: **Match Delta Time**, **Match Set Time Scale** and the others.
`Dt` and `T` are the C++ names alone.

## Finishing a match

When the game reaches its win condition, store the outcome in simulated fields and call
`Match.Finish()`. This marks the current tick as the last one.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Race.generated.h"

UCLASS()
class ARace : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FPlayerID LastPlayer;
	UPROPERTY() FPlayerID Winner;
	UPROPERTY(EditAnywhere) int32 Remaining = 0;
	UPROPERTY() int32 Score = 0;

	SIMULATE() void OnTick()
	{
		if (Remaining != 1) return;
		Winner = LastPlayer;
		Match::Finish();
		Score++;
	}
};
```

The score still increases and later systems still run. Calling `Finish()` again in that tick
has no further effect. Your game decides ties and can still change the winner during the tick.

In a hosted game, the server ends the session with disconnect reason `Ended`. This includes the
hosting player. A guest may never receive the last tick, and a disconnect handler can't rely on
the match still being readable. For a scoreboard or a rematch, set a round-over flag, stop accepting
gameplay input and keep the match running while players review the result. Call `Finish()` only
when you're ready to close the session.

A correction can undo a predicted finish. Keep the finish rule in the simulation, show the
result from [view code](views.md) and validate a competitive result before granting rewards.
Games split across shards cannot use `Match.Finish()`.

## A pause menu

For everyone: any player presses Escape, the match stops on every machine, and each shows the panel. A simulated Actor in the
level holds the pause:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "MatchPause.generated.h"

UCLASS()
class AMatchPause : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly) bool bPaused = false;

	COMMAND(WithSender) void SetPaused(FPlayerID Sender, bool bPause)
	{
		bPaused = bPause;
		Match::SetTimeScale(bPause ? 0 : 1);
	}
};
```

The menu is this machine's own. Use this class as the level's Player Controller:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "MatchPause.h"
#include "PausePlayer.generated.h"

UCLASS()
class APausePlayer : public APlayerController
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly) TSubclassOf<UUserWidget> PanelClass;
	UPROPERTY() TObjectPtr<UUserWidget> Panel;
	UPROPERTY() TObjectPtr<AMatchPause> Held;

public:
	virtual void BeginPlay() override
	{
		Super::BeginPlay();
		for (TActorIterator<AMatchPause> It(GetWorld()); It; ++It) Held = *It;
		Panel = CreateWidget(this, PanelClass);
	}

	virtual void Tick(float DeltaSeconds) override
	{
		Super::Tick(DeltaSeconds);
		if (!Held || !Panel) return;
		if (WasInputKeyJustPressed(EKeys::Escape)) Held->SendCommand<&AMatchPause::SetPaused>(!Held->bPaused);
		if (Held->bPaused == Panel->IsInViewport()) return;
		if (Held->bPaused) Panel->AddToViewport();
		else Panel->RemoveFromParent();
		SetShowMouseCursor(Held->bPaused);
	}

	UFUNCTION(BlueprintCallable) void Resume() { Held->SendCommand<&AMatchPause::SetPaused>(false); }    // the panel's Resume button
};
```

Escape ends Play in the editor: choose another key there, or change the editor's in **Editor Preferences > Keyboard Shortcuts >
Stop**. What moves by `Match::DeltaTime()` stops, and so does physics. Key presses still arrive: leave out what a player
shouldn't do while paused with `if (Match::TimeScale() == 0) return;`, in a `SIMULATE()` method. To let only some players
pause, compare `Sender` in the command.

## Rules and limits

- **Zero cost when unused**: a game whose simulated code never sets the time scale allocates no clock state and runs no
  fixed-step check. The unscaled clocks read the same as the others there.
- **Range `0` to `1`**: negative values, `NaN`, and values above `1` written as constants are refused at build time;
  runtime values below `0`, `NaN`, or above `100` keep the previous scale, and values above `1` are clamped to `1` for
  now (faster than `1` would run more than one fixed physics step per tick).
- **Physics and waits**: while paused (`0`), per-tick methods still run with a `0` scaled delta, commands and events
  still arrive (so a command can resume the match), the physics step is held, and timed waits pause until resumed.
  An integer countdown that subtracts one each tick keeps counting. For a lift carrying two crates,
  handle resume and reset first, then return if the scale is zero before decrementing the lift timer
  or moving either crate. Apply the same guard to any crate that moves in its own tick method.
- **Real seconds while slowed**: to time something in seconds the scale doesn't stretch (slow motion that lasts three
  seconds), add up the unscaled delta (`unscaledDeltaTime`, `unscaled_delta_time`, `UnscaledDeltaTime`) or compare the
  unscaled time.

- **`co_await Match::Wait(Seconds)`, Delay and timers** count the match's scaled time, so a pause holds them.
  `co_await Match::NextTick()` doesn't wait for it.
- **A method called from both a tick and `ON(Touched)`** can't read `Match::DeltaTime()` in a match that sets the scale, since the
  two differ. Pass it from each caller.
- **Unreal's own time**: animations, particles, sound and `Tick` go on while the match is paused. Read `Match::TimeScale()` in
  a simulated method and keep it in a field if they should follow it.
