<!-- Written by the framework's docs tool from its shared page events.md: edit that page and write it again, not this file. -->

# Events

An event is something that happens in the match: a hit, a round that ends. Simulated code sends it, to one entity or
to the whole match, with the values it carries. Its handlers hear it in the match, on every machine, at the end of the
tick it was sent in.

```cpp
USTRUCT()
struct FStruck : public FMatchEvent
{
	GENERATED_BODY()
	UPROPERTY() int32 Damage = 0;
	UPROPERTY() FVector From = FVector::ZeroVector;
};

UCLASS()
class AHero : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Hp = 3;
	UPROPERTY() FVector Home = FVector::ZeroVector;

	ON(Spawned) void Placed() { Home = GetActorLocation(); }

	ON(Struck) void Hurt(const FStruck& Struck)          // in the match: every machine agrees on the health
	{
		Hp -= Struck.Damage;
		if (Hp > 0) return;
		Hp = 3;
		SetActorLocation(Home);
	}
};
```

Something sends it to the entity it happens to:

```cpp
UCLASS()
class ASpikes : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) float Reach = 100;

	SIMULATE() void Prick()
	{
		for (AHero* Hero : Match::FindAll<AHero>())
			if (FVector::Dist(Hero->GetActorLocation(), GetActorLocation()) < Reach)
				Hero->Send(FStruck{.Damage = 1, .From = GetActorLocation()});     // to that hero
	}
};
```

- **An event** carries what a field holds: numbers, bools, enums, vectors, text, a reference to an entity.
- **Sent to an entity**, it is heard by the handlers of that entity's scripts. One that is destroyed no longer hears what is
  sent to it after that: when an entity tells itself of its end, send the event first and destroy it on the next line.
- **Heard at the end of the tick**, after every per-tick method ran, on every machine alike. What a handler changes is
  the match's, rolled back and checked as any field.

A handler takes the event, or nothing where it reads none of it (`ON(Struck) void Flinch()`). `ON` names the event without
its `F`. In a Blueprint, **On Struck (Simulated)** is its event, listed under Cheetah with one for each `FMatchEvent` of
the project, and **Match Send** sends one. With no C++, make a Structure in the Content Browser: wire its Make node to
**Match Send To**, and hear it with **On S_Struck (Simulated)**, or **(Local)** for this machine's sounds and effects.

## To the whole match

An event sent to the whole match reaches every script that has a handler for it.

```cpp
USTRUCT()
struct FRoundOver : public FMatchEvent
{
	GENERATED_BODY()
	UPROPERTY() int32 Number = 0;
};

UCLASS()
class AArena : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Rounds = 0;
	UPROPERTY() float TimeLeft = 60;

	SIMULATE() void Count()
	{
		TimeLeft -= Match::DeltaTime();
		if (TimeLeft > 0) return;
		TimeLeft = 60;
		Match::Send(FRoundOver{.Number = Rounds + 1});                    // to the whole match
	}

	ON(RoundOver) void Begin(const FRoundOver& Round) { Rounds = Round.Number; }
};
```

Each `Match::Send` is one event. At the end of the tick, `Begin` runs once for every `AArena` there is, and an
`ON(RoundOver, Local)` method once for each one this machine shows.

An event is sent to the whole match or to one Actor, not both, since a handler hears it by its own: `Match::Send` of an
event another line sends to an Actor is refused (PUE0003). Make two of it.

## Built-in events

The match sends its own events: an entity made and destroyed, shown and hidden on this machine, a player joining and
leaving, bodies touching.

| Mark | When |
|---|---|
| `ON(EarlySpawned)` | The Actor is made, before its first tick |
| `ON(Spawned)` | Then, once every `EarlySpawned` of what was made with it has run |
| `ON(Destroyed)` | The Actor is destroyed |
| `ON(Shown, Local)`, `ON(Hidden, Local)` | This machine starts showing it (made, or there as it joined) / stops without its destruction (a rollback took it back) |
| `ON(PlayerJoined)`, `ON(PlayerLeft)` | A player (`FPlayerID Player`) joined or left. A join's method may take a second parameter, `bool bRejoined`: whether they [were here before](#a-player-who-comes-back) |
| `ON(Touched)`, `ON(Parted)`, `ON(Hit)` | Bodies start touching, stop, meet fast (see [Physics](physics.md)) |
| `ON(MoveCompleted)` | The Actor's [Purr Path Following](navigation.md#an-agent) ended a move: it arrived, was blocked or was stopped |
| `ON(SmartLinkReached)` | The Actor's path goes over a smart link, and it's where that begins: [your code takes it across](navigation.md#jumps-and-ladders) |

Unreal's own `BeginPlay`, `EndPlay` and `Tick` stay Unreal's, on this machine. So are `NotifyHit` and
`OnComponentBeginOverlap`, which come of Unreal's own physics: the match's bodies are heard by `ON(Hit)` and `ON(Touched)`.

**A plain script**, such as a menu's, isn't simulated, so none of these reach it. `Session` tells it who joined and left:
[Show who is in the match](network.md#show-who-is-in-the-match).

### A player who comes back

A player who left, or whose connection was lost, joins again when they come back. `bRejoined`, the second parameter of an `ON(PlayerJoined)` method, says so:

- **True**: this player was in this match before. After a [checkpoint](saved.md#who-comes-back-to-a-saved-match) is loaded,
  it's true for every player number the saved match had seen.
- **False**: someone new, also where a full match gave them the number of a player who left long ago. Start over what
  you keep for each player, such as a score.
- **False** as a scene opens and its objects hear the players already in the match: nobody left.

Whether they still have a body is another question, since your game may have removed it as they left. Look for it:

```cpp
UCLASS()
class ALobby : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TSubclassOf<AHero> HeroClass;
	UPROPERTY() TMap<FPlayerID, int32> Scores;

	ON(PlayerJoined) void Join(FPlayerID Player, bool bRejoined)
	{
		if (!bRejoined) Scores.Add(Player, 0);                   // someone new
		for (AHero* Body : Match::FindAll<AHero>())
		{
			if (Body->OwnerId == Player) return;                 // they still have their body
		}

		AHero* Made = Match::Spawn(HeroClass, GetActorLocation());
		Made->GiveOwnership(Player);
	}
};
```

A player is known by the run of the game they joined with. One who closes the game and starts it again comes back as
someone new, unless your game [checks who joins](who-joins.md): the same account is the same player.

## On this machine

The same event can start an effect on this machine: a method marked `ON(Event, Local)` hears it as this machine predicted the tick,
and a method marked `ON(Event, Local, Verified)` once the server confirmed it. A field that changes has handlers of its own. Both are in
[What only this machine shows](views.md), with its "Reacting when a field changes".

| Handler | Runs | For |
|---|---|---|
| In the match | On every machine, in the match | Rules: health, score, spawning |
| method marked `ON(Event, Local)` | On this machine, at once | Effects that should feel instant |
| method marked `ON(Event, Local, Verified)` | On this machine, once the server confirmed it | What must never be wrong: a "you won" screen, an achievement |

A confirmed event can arrive without a predicted one. For example, your machine may predict
that a remote musician pressed no keys, then hear the chord only when the server confirms the tick.
If you want immediate feedback for your own notes and one sound for each remote chord, play
your own notes on prediction and other players' chords on confirmation. Include the player
in the event so each handler can tell which sounds to play.

A handler of this machine's is a method of an Actor, marked `Local`, and a `UFUNCTION()`:

```cpp
UCLASS()
class AHeroShown : public AHero
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> Grunt;

	ON(Struck, Local) UFUNCTION() void Flash(const FStruck& Struck)            // as this machine predicted it
	{
		UGameplayStatics::PlaySoundAtLocation(this, Grunt, GetActorLocation());
	}
	ON(RoundOver, Local, Verified) UFUNCTION() void Banner(const FRoundOver& Round);   // once the server confirmed it
	ON(PlayerJoined, Local) UFUNCTION() void Welcome(FPlayerID Player);
};
```

A widget hears one through an Actor: bind it to a delegate of yours that such a method broadcasts.
