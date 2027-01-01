<!-- Written by the framework's docs tool from its shared page coroutines.md: edit that page and write it again, not this file. -->

# Waiting in the match's time

Simulated code can wait: a mine that arms itself after a moment, a reload, a door that closes three seconds after it
opened. A wait runs in the match's time, the same on every machine. It is rolled back and replayed with the match,
and what the code changes after it is checked every tick like the rest. A wait in seconds counts whole ticks, at least one,
so a loop with a wait of 0 seconds in it goes round once a tick. It holds while the match is paused and slows with it
([The match clock](time-scale.md)).

```cpp
UCLASS()
class ATimedMine : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() bool bArmed = false;

	ON(Spawned) FMatchTask ArmAndDetonate()
	{
		co_await Match::Wait(0.4f);
		bArmed = true;
		co_await Match::Wait(0.4f);
		Destroy();
	}
};
```

A method that returns an `FMatchTask` waits with C++'s own `co_await`: an `ON(...)` handler, or a method your simulated code
calls.

- `co_await Match::Wait(Seconds)` waits in the match's time;
- `co_await Match::NextTick()` waits one tick;
- `co_await Match::WaitUntil([this] { return bReady; })` waits until that is so, asked once a tick, and `WaitWhile` while it is. Where it is
  so already, it goes on a tick later;
- `co_await Reload(4)` runs another such method and goes on when it ends.

Called without `co_await`, one runs on by itself while the caller goes on. A `SIMULATE` or `COMMAND` method can't wait: have
it call one that does. Keep what a call returns to stop it or ask about it:

```cpp
UCLASS()
class AGun : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Ammo = 6;
	UPROPERTY() FMatchTask Reloading;

	COMMAND(WithOwnership) void Fire()
	{
		if (Ammo == 0 || Reloading.IsRunning()) return;
		Ammo--;
		if (Ammo == 0) Reloading = Reload();
	}

	COMMAND(WithOwnership) void Holster() { Reloading.Cancel(); }

	FMatchTask Reload()
	{
		co_await Match::Wait(1.5f);
		Ammo = 6;
	}
};
```

A wait ends with its Actor. In a Blueprint's simulated graph, **Delay**, **Delay Until Next Tick** and **Retriggerable
Delay** wait in the match's time.

## Timers

`GetWorldTimerManager()` in simulated code is the match's: a timer set there counts the match's time and is rolled back
with it.

```cpp
UCLASS()
class ATurret : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FTimerHandle Aiming;
	UPROPERTY() int32 Shots = 0;

	ON(Spawned) void Begin() { GetWorldTimerManager().SetTimer(Aiming, this, &ATurret::Shoot, 0.5f, true); }

	void Shoot()
	{
		Shots++;
		if (Shots == 6) GetWorldTimerManager().ClearTimer(Aiming);
	}
};
```

`SetTimerForNextTick`, `PauseTimer`, `UnPauseTimer`, `IsTimerActive` and `GetTimerRemaining` work too, and so do a
Blueprint's **Set Timer by Event** and **Set Timer by Function Name**. A timer calls a method of its own class that takes
nothing; a lambda is refused. `SetLifeSpan(3)` destroys the Actor three seconds of the match later.

## Timelines

A Blueprint's **Timeline** plays in the match when a simulated event is wired to it, so a door is as far open for every player:

1. In your simulated Blueprint's Event Graph, choose **Add Timeline** and draw its tracks as usual.
2. Wire **On Spawned (Simulated)**, or any other simulated event, to its **Play**.
3. Wire its **Update** to what it moves. **Update**, **Finished** and event tracks run in the match.

- For what only the screen shows, like a light's brightness, read the Timeline's tracks in **Event Tick**.
- Leave **AutoPlay** off. A Timeline with it on plays on each machine by itself, and can't change the match.
- **Set Play Rate**, **Set Looping**, **Set New Time** and the rest work on a **Get** of the Timeline.
- C++ has no Timelines in simulated code: keep a time in a variable, and read a [curve](curves.md) at it.

## Who runs code that waits

Every player's machine runs it, with the rest of the match. A player who joins in the middle goes on from where it is:
a countdown they walk into ends for them on the same tick as for everyone.

If you [hide something](visibility.md), code that waits follows the rule of
[commands](commands.md#who-runs-a-command): it runs on each machine whose player can see its object and the parts of
it that the code uses. A player who sees the object only later goes on with it from then.

A value kept in a local variable over a wait goes only to players who may have it. Where it was read from something a
player can't see, their machine doesn't run the rest, and receives what that changes on the objects they can see. To
keep something of another object over a wait, keep the object and read its field after the wait.
