<!-- Written by the framework's docs tool from its shared page cheating.md: edit that page and write it again, not this file. -->

# Cheating: what works and what doesn't

Sooner or later, a player will open your game in a memory editor and give themselves a million gold. Almost always,
all they get is a wrong number on their own screen. In the match, they still have 40.

That's because a player's machine never tells the others how much gold it has, where it is or who it hit. It sends only
**what the player did**: the keys, the stick, the button they clicked. The same code then works out the result on every
machine. If someone changes their copy of the game, it gets a different answer, and nobody else believes it.

## What a cheater can try

| The cheater tries to | Does it work? |
|---|---|
| Give themselves health, ammo or gold | **Almost never.** Only their own screen changes, with the two exceptions below |
| Teleport, fly or walk through walls | **No.** Your game's rules move every player |
| Speed up their game to act more often | **No.** The match doesn't run on their clock |
| Skip a cooldown, or buy without paying | **Only if your code doesn't check.** See [Check what players ask for](#check-what-players-ask-for) |
| See enemies through walls, or read other players' cards | **Yes, unless you hide them.** See [Keep secrets off their machine](#keep-secrets-off-their-machine) |
| Say they won when they lost | **Yes, if you take their word for it.** See [Don't ask the player who won](#dont-ask-the-player-who-won) |
| Let a program aim or play for them | **Yes.** See [What Cheetah can't stop](#what-cheetah-cant-stop) |

There are two exceptions:

- **A player who hosts.** Everyone follows the host's copy of the match. If the host gives themselves a million gold,
  they have a million gold.
- **A player who has been alone in a Consensus room for a while.** Whoever joins plays the match again from the start on
  their own machine, so they get the right one. If that would take more than 20 seconds, they get the lone player's copy
  instead, million gold included. Players who work together and outnumber the others can pass on a wrong copy at any
  time. To rule out both, set [Late Joiners](consensus.md#late-joiners) to **Always Checked**: joining a long match then
  takes longer, and nobody ever takes a copy. Either way, [checking the match](check-match.md) tells you who really won,
  because it plays the match again from the start.

## Choose who runs the match

So the first question is whether any player should be the host:

| [Hosting Mode](network.md) | Can a player change the match? | Can you hide things from players? | Can you trust the result? |
|---|---|---|---|
| **Player Hosted** | The host can | Yes, except from the host | No |
| **Consensus**, the default | Only one who was alone in it for a while, unless you [always check](consensus.md#late-joiners) | No, every machine has the whole match | Yes, once you [check it](check-match.md) |
| **Dedicated Server** | No | Yes, from everyone | Yes, your own server ran it |

- **Friends playing together:** any of them is fine.
- **Players compete, and nothing is secret,** as in a race, a fighting game or a sports game: use
  [Consensus](consensus.md).
- **Players compete, and something is secret,** such as cards, hidden roles or who is behind a wall: use a [dedicated
  server](network.md#dedicated-servers).

## Check what players ask for

Cheetah makes every player follow your rules. It can't enforce a rule you didn't write.

A cheater can send any [command](commands.md), with any values, as often as they like. So a command should say **what
the player wants**, never what they got:

```cpp
UCLASS()
class AWallet : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Gold = 40;
	UPROPERTY() int32 Potions = 0;

	// Don't: a cheater sends AddGold with 1000000
	COMMAND(WithOwnership) void AddGold(int32 Amount)
	{
		Gold += Amount;
	}

	// Do: the player asks, and the match decides
	COMMAND(WithOwnership) void BuyPotion()
	{
		if (Gold < 30) return;
		Gold -= 30;
		Potions++;
	}
};
```

A cheater can send the second one a thousand times and still never gets a potion they can't pay for.

Check these in simulated code (code that is part of the match), not in the button that sends the command:

- **The rules of the action:** the price, the cooldown, the distance, whose turn it is.
- **[Input you fill in yourself](input.md#what-a-cheater-can-send):** limit each value before you use it. A cheater can
  send any number.
- **[Shots at what a player saw](physics.md#hitting-what-a-player-saw):** keep **Max Rewind** short. A cheater can claim
  to see as far back as you allow.

## Keep secrets off their machine

A cheater can read everything their machine has, even what you never draw. Turning off an enemy's model or showing a
card face down hides nothing from them.

The only safe secret is one their machine never receives. [Hiding state from players](visibility.md) shows how to do
that, with a dedicated server or a host.

The next random number is a secret too. Every machine rolls [the same ones](random.md), so a cheater can know a roll
before it happens. If that matters in your game, [make the roll where players can't see
it](visibility.md#predicting-without-a-secret).

## Don't ask the player who won

Before you give out a rank or a reward, get the result from somewhere a player can't touch:

- **In a Consensus room,** ask purrnet.dev to [check the match](check-match.md). It plays the whole match again on its
  own servers and tells your server who really won.
- **On a dedicated server,** your server ran the match, so it already knows.

To know which account won, [choose who plays](ranked-matches.md) in a Consensus room, or [check each player's
account](who-joins.md) on a dedicated server.

Keep ranks, coins and unlocks on your server too. A player can edit anything [saved on their device](saved.md).

## What Cheetah can't stop

**Aimbots and bots.** A program that aims or plays for someone sends the same input as a very good player. No rule is
broken, so checking the match doesn't catch it either.

Cheetah is not an anti-cheat program. It doesn't look at what else runs on a player's computer. If your game needs that,
use an anti-cheat program as well.

## Next

- [Hiding state from players](visibility.md): keep cards, clues and positions off other machines.
- [Check a finished match](check-match.md): find out who really won.
- [Ranked matches: choose who plays](ranked-matches.md): tie each player to an account.
- [Commands](commands.md): decide who may send each one.
