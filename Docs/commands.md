<!-- Written by the framework's docs tool from its shared page commands.md: edit that page and write it again, not this file. -->

# Commands and ownership

A button, a menu, a chat box or a test is this machine's code: it can't change the match by itself. It sends a
**command**. The server chooses the tick and supplies the player who sent it. Every player's machine then runs the
same command on that tick, if it can see [what the command uses](#who-runs-a-command).

Every command says who may send it:

- **Only the owner** of the object it is called on (see [owners](spawning.md)). Use this for what a player does to
  their own things.
- **Any player**, with the sender handed to the command. Check the sender yourself before acting: a cheater can send
  any command with any values.

A command with neither is refused.

A number a player sends is never NaN or infinity, and otherwise it's whatever they sent: check it, as `Rename` checks its
text below.

In a Blueprint, a command is a Custom Event with a **Match Command** node right after it, where **With Sender** or
**With Ownership** is ticked. Calling the event sends it.

```cpp
UCLASS()
class ARacer : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FString DisplayName = TEXT("Player");
	UPROPERTY() bool bTaken = false;
	UPROPERTY() int32 Cheers = 0;
	UPROPERTY() FPlayerID LastCheer;

	// Only the player who owns this racer may rename it
	COMMAND(WithOwnership) void Rename(const FString& NewName)
	{
		if (NewName.IsEmpty() || NewName.Len() > 16) return;
		DisplayName = NewName;
	}

	// Any player may take a racer nobody has taken
	COMMAND(WithSender) void Claim(FPlayerID Sender)
	{
		if (bTaken) return;
		bTaken = true;
		GiveOwnership(Sender);
	}

	// Any player may cheer, and the racer keeps who did last
	COMMAND(WithSender) void Cheer(FPlayerID Sender)
	{
		Cheers++;
		LastCheer = Sender;
	}
};
```

## Sending a command from this machine's code

An unowned scene object can receive a command from any player when the command takes the sender.
In the example above, the claim command checks that the racer is free before giving ownership to the sender.
After that, only its owner can rename it.

From a widget, an input event or any other code of this machine's, send one with `SendCommand`, with the method and what it
takes. Leave out the sender: the match knows who sent it. The compiler checks the method and each value as the method takes
them. The call queues a request, so read its result once the match has run it. Calling the method itself,
`Racer->Claim(...)`, is refused in `Tick` and what it calls: it would change nothing in the match.

```cpp
UCLASS()
class UMatchHud : public UUserWidget
{
	GENERATED_BODY()
public:
	UPROPERTY() TObjectPtr<ARacer> Racer;

	UFUNCTION() void OnRenameClicked(const FText& Text) { Racer->SendCommand<&ARacer::Rename>(Text.ToString()); }
	UFUNCTION() void OnClaimClicked() { Racer->SendCommand<&ARacer::Claim>(); }
	UFUNCTION() void OnCheerClicked() { Racer->SendCommand<&ARacer::Cheer>(); }
};
```

With `WithSender` the method's first parameter is the `FPlayerID` who sent it. A component's command is sent through it:
`Hero->Health->SendCommand<&UHealth::Refill>(5)`.

A command sent while this machine is in no match, or while too many are still waiting to be sent, isn't kept for later. It's
an error that says which command and why, like `Health.Refill wasn't sent: this machine is in no match.`

## What a command can carry

Numbers, `bool`, enums, `FString`, vectors, rotations, colors, an `FPlayerID`, a simulated Actor, a `USTRUCT` of yours with those,
and a `TArray` of them, in the struct too: several orders as a `TArray<FOrder>`, each with an item and how many. What's in a
`TArray` can't contain text or another `TArray`. A `TMap` and a `TSet` can't be sent.

Use [input](input.md) for a held control such as throttle. The match samples it every tick.
For a discrete action such as switching tracks, send one command when the player presses the button.
For voice chat or a cursor, which no rule of the game depends on, send a [packet](packets.md).

You can send many commands at once, like one for each object a player places from a blueprint. They all arrive, in
the order you sent them: the match runs up to 16 of a player's commands in a channel each tick, and the rest wait
their turn. A command is refused, with a message, once 4,096 are waiting in its channel, which only code that sends
without stopping gets to. A headless test can run hundreds of frames between ticks, so have it send a request once
and wait for its result in the match, with a timeout.

## Who runs a command

The server runs every command. A player's machine runs it too when it can see what the command works on: the object
it is called on, the objects you pass to it, and the parts of them that its code uses. If you don't
[hide anything](visibility.md), that is every player.

A player who can't see one of those doesn't receive the command, or the values it was called with. They receive what
it changed, on the objects they can see. So a card kept in a part only its owner sees needs nothing more: the command
that picks it uses that part, and stays between the owner and the server
([the card table](visibility.md#audiences-of-several-players)).

This one uses nothing hidden, but what it is called with is private. `Secret` keeps it on the server, whatever
its code uses:

```cpp
UCLASS()
class AReferee : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Reports = 0;    // everyone sees how many there were

	// No other player learns who was reported
	COMMAND(WithSender, Secret) void Report(FPlayerID Sender, FPlayerID Player)
	{
		if (Player != Sender) Reports++;
	}
};
```

- The mark is for a game that hides state. In one that hides nothing, every machine runs the whole match and needs
  every command, so the mark is allowed there and changes nothing.
- A command that changes who sees what stays on the server without the mark.
- What a command changes on a machine that didn't run it is sent to that machine. For one called many times a second,
  prefer to let the players who see its results run it.

## Acting on a predicted turn

A client can show tick 90, when the stone stops, while the server is still on tick 87. A launch sent now can
run on tick 88 and fail the server's “still moving” check. The request carries no instruction to wait for tick 90.
It can also run later if delivery takes time or an earlier ordered command is missing.

For a one-shot action, enable the button on a [verified event](events.md) announcing the turn. Still check the
sender, turn and phase in the handler. Two players can act on the same confirmed state.

The same timing matters after a scene change. A guest can already see a new object while the server
is still in the previous scene. A command addressed to that object can arrive before it exists.
Wait for confirmation of the new scene and its target before enabling the action.

For example, give a shared machine each job's round, ticket and step. Send all three with a request. Reject a
stale ticket or step, report a busy arm separately, and advance the step on success. A second request for the
same step then can't operate the arm twice. Retry a busy request only while that same step is current, with a
deadline. A fixed delay alone can't tell you whether the first request succeeded.

To diagnose a refusal, record the requested step and the client's predicted and verified ticks at send time.
Compare them with the server's execution tick, sender, current step and reason for refusal. A rejection count
alone can't distinguish a busy arm from a step another player already took.

A command may also change who sees what: a hand of cards shown to everyone when its player folds, the table's cards
for the players who sat down. [Hiding state from players](visibility.md#audiences-of-several-players) has a
turn-based card table built of commands and audiences.

## Two players changing one switch

Either player can flip this switch. Send the revision shown when the player clicked. The match accepts
the first request it processes for that revision and remembers who flipped the switch. Later requests
for the same revision leave the switch where it is.

```cpp
UCLASS()
class ARouteSwitch : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Revision = 0;
	UPROPERTY() bool bDiverted = false;
	UPROPERTY() FPlayerID LastOperator;

	COMMAND(WithSender) void Flip(FPlayerID Sender, int32 Expected)
	{
		if (Expected != Revision) return;
		bDiverted = !bDiverted;
		LastOperator = Sender;
		Revision++;
	}
};
```

From a button, call `Route->SendCommand<&ARouteSwitch::Flip>(DisplayedRevision)`.

For a two-player test, have both players send revision 0. Wait for revision 1 on both machines
with a deadline. Check that both show the diverted route and the same operator. Send revision 0
again, then send revision 1 from the same player. The ordered requests should leave both machines
at revision 2 with the original route restored. Keep the revision increasing across round resets
so a delayed click from a previous round can't match a new one.

## Refused

- A `COMMAND()` with neither `WithSender` nor `WithOwnership` (PUE0003).
- A write of a match field in `Tick` or an `ON(..., Local)` method (PUE0006): send a command.
- A Blueprint that isn't simulated, such as a widget, a Player Controller or a level's, that sets a simulated class's
  variable or calls a function of its that changes the match (PUE0006, on the node). In the simulated Blueprint, put a
  Match Command node after a Custom Event, and call that event.
- Unreal's own `UFUNCTION(Server, Reliable)` on a simulated class: write a `COMMAND`.
