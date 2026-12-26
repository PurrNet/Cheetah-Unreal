<!-- Written by the framework's docs tool from its shared page random.md: edit that page and write it again, not this file. -->

# Random numbers

In simulated code, the engine's own random calls give the match's numbers: every machine rolls the same ones, and a
rollback replays the same values. The server seeds each match as it starts, so separate matches can roll differently.

A guest can replay the same rolls. To keep a deal private, keep both the deal and its source off
the guest. See [predicting without a secret](visibility.md#predicting-without-a-secret).

The world hash covers the match's state. If the game never uses the match seed (no match rolls, seed reads or
generator fields in match state), the seed is left out of that state. Two solo runs with the same build, starting
state and inputs can then have identical hashes at the same tick. To try the random calls, record the rolls
themselves. A single roll can repeat even with different seeds.

```cpp
UCLASS()
class AWanderer : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) float ArenaHalfSize = 800;
	UPROPERTY() FVector Target = FVector::ZeroVector;
	UPROPERTY() int32 Kind = 0;
	UPROPERTY() bool bBonus = false;

	SIMULATE() void Pick()
	{
		Target = FVector(Match::FRandRange(-ArenaHalfSize, ArenaHalfSize), Match::FRandRange(-ArenaHalfSize, ArenaHalfSize), 0);
		Kind = Match::RandRange(0, 2);      // 0, 1 or 2: both ends included, as FMath::RandRange's
		bBonus = Match::FRand() < 0.05f;
	}
};
```

The match's have Unreal's names, under `Match::`: `Match::RandRange(Min, Max)` of whole numbers, both ends included,
`Match::FRandRange(Min, Max)`, `Match::FRand()` (from 0 up to 1) and `Match::VRand()` (a direction). `FMath::RandRange` and
an `FRandomStream` in simulated code are refused, and the message names the one to write. An array's `Shuffle` in a Blueprint rolls the
match's. The nodes are **Match Random Integer** and **Match Random Float**.

## A number from a position

A hash turns a value into a whole number, the same on every machine and every time the game starts. Use one to give
each cell of a map its own look or loot, without keeping it:

```cpp
UCLASS()
class ATile : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FIntVector Cell = FIntVector::ZeroValue;
	UPROPERTY() int32 Look = 0;

	SIMULATE() void Pick()
	{
		Look = GetTypeHash(Cell) % 6;       // 0 to 5
	}
};
```

`GetTypeHash` takes a number, a `bool`, an enum, an `FVector`, `FVector2D`, `FVector4`, `FIntPoint`, `FIntVector` or
`FQuat`, and gives 0 to 2147483647. `HashCombine(A, B)` puts two together. In simulated code the number is the match's,
and isn't the one `GetTypeHash` gives in `Tick`.

Positions that look equal can differ slightly, and then their hashes have nothing in common. Hash a cell of whole
numbers instead of a position.

## What only this machine shows

In this machine's code, a `Tick`, a method marked `ON(Event, Local)` or a View, the same calls are the engine's own: each
machine rolls its own numbers. Use them for what only shows, such as a particle's jitter or which of three hit
sounds plays.
