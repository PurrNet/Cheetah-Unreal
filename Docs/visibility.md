<!-- Written by the framework's docs tool from its shared page visibility.md: edit that page and write it again, not this file. -->

# Hiding state from players

What a player's machine receives, a cheater can read. `Visibility` keeps an object, or one part of its data, from
being sent to the players who shouldn't have it: cards in a hand, a spy's intel, an enemy team's base. The server
leaves hidden state out of the data it sends. A guest can still calculate anything derived from public
state and shared simulation code. See [predicting without a secret](#predicting-without-a-secret).

First say who may see, with an `Audience`: everyone, nobody, one player, or a list of players. Then give it to what you
hide.

Publishing a component reveals every field in it. If you publish a score, keep the card that earned it
in a separate private component. Check what the points themselves reveal, too. A perfect score against
a public target can identify the card even when you never send its value.

The fixed codes below make it easy to check who receives a component. Anyone with the game can read
a constant. For a private value supplied during play, see [the card table](#audiences-of-several-players).

## One part of an object

```cpp
UCLASS()
class USecretIntel : public USimulatedComponent
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 VaultCode = 0;
};

UCLASS()
class ASpyAgent : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<USecretIntel> Intel;

	ASpyAgent()
	{
		Intel = CreateDefaultSubobject<USecretIntel>(TEXT("Intel"));
	}

	ON(Spawned) void Begin()
	{
		Visibility::Set<USecretIntel>(this, FAudience::Only(OwnerId));   // only the owner receives the intel
		Intel->VaultCode = 7331;
	}
};
```

The object itself is still seen by everyone: only that part is hidden. An `Audience` is `All`, `None`, `Only(player)`
or `From(players)`, and `Add`, `Remove` and `Contains` change and read one you made.

On `PlayerLeft`, remove the departing player from private audiences or destroy their private
objects. Otherwise the next player assigned that number could receive the previous player's hand.
To restore a hand on reconnect, first check the account as described in
[When a player number is reused](who-joins.md#when-a-player-number-is-reused).

### Reading a hidden component in a HUD

In Unreal they are `FAudience::All()`, `None()`, `Only(Player)` and `From(Players)`, with `Add`, `Remove` and `Contains`.
`Visibility::Reset<USecretIntel>(this)` shows the component again to whoever sees the Actor.

What a machine isn't shown stays on its Actor as its class made it, so ask for it with `TryGetComponent` in your own code. It's
null while the component is hidden. Zero is a valid code.

```cpp
void AIntelHud::DrawHUD()
{
	if (const USecretIntel* Intel = Agent ? Agent->TryGetComponent<USecretIntel>() : nullptr)
	{
		DrawText(FString::FromInt(Intel->VaultCode), FLinearColor::White, 20, 20);
	}
}
```

`FindComponentByClass` finds it either way. The player who hosts has every component: a HUD there asks `Agent->IsOwner()` too.
In a Blueprint the nodes are **Match Set Component Visibility**, **Audience Only** and **Try Get Component**.

## Whole objects, shared by a group

A group hides whole objects from everyone outside it. Many objects share one group, and changing who is in the group
changes it for all of them at once.

For Actors already in the level, have a manager create the group in `ON(EarlySpawned)` with
`Clues = Visibility::CreateGroup(FAudience::None());`. Give each clue a reference to the manager in Details
(`UPROPERTY(EditAnywhere) TObjectPtr<AVault> Manager;`). In the clue's `ON(Spawned)`, call `Visibility::Set(this, Manager->Clues);`.
The manager can then reveal the existing clues together, just as for spawned clues below. An Actor of the level that this machine
isn't shown is neither drawn nor ticked, and comes back in its place.

```cpp
UCLASS()
class AVault : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FVisibilityGroup Clues;

	ON(Spawned) void Begin()
	{
		Clues = Visibility::CreateGroup(FAudience::None());            // nobody sees the clues yet
		AVaultClue* Clue = Match::Spawn<AVaultClue>(GetActorLocation());
		Clue->Code = 7331;
		Visibility::Set(Clue, Clues);
	}

	COMMAND(WithSender) void Unlock(FPlayerID Sender) { Visibility::Set(Clues, FAudience::Only(Sender)); }

	COMMAND(WithSender) void Lock(FPlayerID Sender) { Visibility::Set(Clues, FAudience::None()); }
};
```

Each clue hears it when this machine starts or stops receiving it, in a method marked `ON(Event, Local)`:

```cpp
UCLASS()
class AVaultClue : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Code = 0;
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> Found;
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> Lost;

	ON(Shown, Local) UFUNCTION() void Appear() { UGameplayStatics::PlaySoundAtLocation(this, Found, GetActorLocation()); }   // this machine starts receiving it
	ON(Hidden, Local) UFUNCTION() void Vanish() { UGameplayStatics::PlaySoundAtLocation(this, Lost, GetActorLocation()); }   // ...and stops
};
```

A part of an object can use a group too, in place of an `Audience`. Destroying a group
(`Visibility.DestroyGroup(group)`) leaves what still uses it hidden, never shown to everyone.

`Visibility::DestroyGroup(Group)` in C++, and `Visibility::Set<USecretIntel>(this, Clues)` gives a component a group.

## Changing who sees

Change who may see whenever the match needs, from any simulated code: a command, an event, a tick.

```cpp
UCLASS()
class ADossier : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<USecretIntel> Intel;

	ADossier()
	{
		Intel = CreateDefaultSubobject<USecretIntel>(TEXT("Intel"));
	}

	ON(Spawned) void Begin()
	{
		Visibility::Set<USecretIntel>(this, FAudience::None());
		Intel->VaultCode = 1234;
	}

	COMMAND(WithOwnership) void Share()
	{
		Visibility::Set<USecretIntel>(this, FAudience::All());         // everyone receives the intel from now on
	}
};
```

## Audiences of several players

An audience of some players is made from a list of them. An audience is a value: one you keep grows and shrinks with
`Add` and `Remove`, and after changing it you hand it back to the group or the part it is for, and the change reaches
the players on the next tick.

Each player secretly chooses one card from their own deck, then reveals it. Only seated players see
the table's cards. Spawn each seat with its player as owner. Call the choice command from the player's
UI, then the reveal command when they're ready. The server rejects a second choice.

The choice stays between the server and the player who makes it, because the
[command](commands.md#who-runs-a-command) that makes it uses a part the other guests can't see. They receive no
card value until reveal. The host can always read it. Keep the choice out of shared inputs and predicted
ticks, including spawn handlers. A guest can repeat a deal made from shared [random numbers](random.md).

```cpp
UCLASS()
class UHand : public USimulatedComponent
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Card = 0;
};

UCLASS()
class ASeat : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<UHand> Hand;
	UPROPERTY() bool bChosen = false;

	ASeat()
	{
		Hand = CreateDefaultSubobject<UHand>(TEXT("Hand"));
	}

	ON(Spawned) void Sit()
	{
		Visibility::Set<UHand>(this, FAudience::Only(OwnerId));    // the player in this seat alone
	}

	COMMAND(WithOwnership) void Choose(int32 Card)
	{
		if (bChosen || Card < 1 || Card > 52) return;
		bChosen = true;
		Hand->Card = Card;
	}

	COMMAND(WithOwnership) void Reveal()
	{
		Visibility::Set<UHand>(this, FAudience::All());            // everyone sees the card
	}
};
```

The table, which deals the turns and shows its cards to whoever sat down:

```cpp
UCLASS()
class ATable : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() TArray<FPlayerID> Seated;
	UPROPERTY() int32 Turn = 0;                                     // whose turn: an index into Seated
	UPROPERTY() FVisibilityGroup Cards;

	ON(Spawned) void Open() { Cards = Visibility::CreateGroup(FAudience::None()); }

	COMMAND(WithSender) void SitDown(FPlayerID Sender)
	{
		if (Seated.Contains(Sender)) return;
		Seated.Add(Sender);
		Visibility::Set(Cards, FAudience::From(Seated));            // the table's cards, for everyone seated
	}

	COMMAND(WithSender) void EndTurn(FPlayerID Sender)
	{
		if (Seated.Num() == 0 || Seated[Turn] != Sender) return;    // only the player whose turn it is
		Turn = (Turn + 1) % Seated.Num();
	}
};
```

A kept audience does the same a player at a time: made from the list once, a player who stands up is taken out of it
with `Remove` and one who sits down put in with `Add`, and the audience is handed back to the group after each change.
A command that changes who sees what [runs on the server alone](commands.md#who-runs-a-command), so nobody learns more
from it than the audience lets them.

## Predicting without a secret

A guest can run a join handler before receiving the server's correction. If that handler deals both
players' cards from shared inputs, the guest can create both hands locally, even when the server sends
only one. Filtering the HUD cannot make that deal private. Keep private decisions on the server: deal in a
[command](commands.md#who-runs-a-command) marked `Secret`, which runs only there. Another option is to place the
dealer in a group with no audience **before** guests join and deal only where the dealer is present. For
unpredictable outcomes, keep the source of the secret off the guest as well. A shared random sequence
can be reproduced locally.

A hidden component is absent from the match data sent to that client. Test for it before reading it. A missing reserve price doesn't
mean the reserve is zero. Keep the public auction clock running everywhere, calculate the sale where the
reserve exists, and announce the result on a [verified event](events.md).

Keep the presence check close to the work that needs the secret. For example, if only the hacker sees a laser
grid, skipping the whole tick when the grid is missing also skips the thief's public movement and timers.
Run those independently. Let the grid decide whether to raise the alarm and expose only the intended result.
Every public change that depends on a secret can cost a correction on a machine without it.

Code that waits runs on the machines of the players who can see its object, also for a guest who joins or sees the
object while it waits ([who runs code that waits](coroutines.md#who-runs-code-that-waits)).

## What hiding costs on the network

Each machine runs the match itself, so what every player can see costs next to nothing to keep in sync, however many
objects move. What a guest's machine couldn't work out has to be sent:

| What | What a guest receives |
|---|---|
| An object that everyone sees moves, fights, dies | Nothing for the object itself |
| An object comes into view | The object, once |
| Something hidden changes something the guest sees | The changed object |
| A [command](commands.md#who-runs-a-command) a guest runs too | The command, as it was called |
| A command a guest doesn't run | What it changed, where the guest sees that |
| A player's [input](input.md) | The input, unless it works on something hidden (below) |
| Code that waits, on an object the guest sees | Nothing if the guest saw it start, or what it goes on with, once |
| An event sent to the whole match by an object the guest can't see | That tick's events |

Send an event to the object it is about rather than to the whole match. Only the players who see that object then
receive it. Keep the whole match for what everyone should hear, such as the end of a round. See
[events](events.md).

A guest isn't sent a player's input while something that player owns is hidden from the guest, and the code that reads
the input:

- runs on it
- changes it, or uses a hidden part of it
- changes who sees what

What the input moved is then corrected on that guest's machine, many times a second. Anything else a player owns can be
hidden at no such cost. So read the input on the objects everyone sees, and use a
[command](commands.md#who-runs-a-command) for what a player does to something hidden.

## Comparing hashes

Time travel hashes the world held on this machine at the shown tick. In a full-world match, compare the same
match and build after both peers have verified the chosen tick. Check that both actually show that tick.

With visibility, the server keeps private rules and each guest holds a projection. The network checks that
guest against the server's projection for that player. The host and guest can have different time travel
hashes even when everyone sees every object. Turning off hiding at runtime leaves the projection code in place.
Compare confirmed public results at the same tick and check each role's access separately. For a full-world
control, build both peers without visibility references.

## Testing a secret

Run the same match twice with the same public actions. For example, swap two private votes from
2 and 5 to 5 and 2. The public total stays 7. On an observer, record which fields are present,
their values and the HUD each frame from join through reveal. Compare the runs at the same game
steps. Check transient frames too. A predicted ballot with initial values can appear briefly.
Record its fields so you can tell whether they change with the private vote.

In a disposable build, deliberately show the observer one vote. The comparison should now fail
before reveal. This also checks that the test reads the field where a leak would occur.

## Good to know

- **The host sees everything.** A player who hosts runs the match on their machine, so it has every object (as does the
  editor's Play, playing alone). Test what is hidden with a second machine, and use a [dedicated server](network.md#dedicated-servers)
  where no player should hold the whole match. In a game where one side must not see the other (a seeker and
  hiders), the host shouldn't play on that side, or the match should run on a dedicated server, where no player is
  the host.
- **No host migration.** No player holds the whole world, so a game that hides state can't hand the match to another
  player when the host leaves ([When the host leaves](network.md#when-the-host-leaves)).
- **What a player can't see doesn't reach them any other way.** They don't receive the
  [commands](commands.md#who-runs-a-command) that use it, or the events and `View` lambdas of a hidden object.
