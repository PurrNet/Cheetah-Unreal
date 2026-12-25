<!-- Written by the framework's docs tool from its shared page collections.md: edit that page and write it again, not this file. -->

# Lists, maps and sets in match state

Your simulated code keeps its state in the lists, maps and sets you already use. They are the match's state like any
other field: sent, rolled back, replayed and checked every tick, the same on every machine. You call the methods you
know. The few that can't mean the same thing in a match are refused on the line, with what to write instead.

```cpp
UCLASS()
class AScoreboard : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() TArray<int32> Recent;
	UPROPERTY() TArray<FString> Names = { TEXT("zeta"), TEXT("Alpha"), TEXT("beta") };
	UPROPERTY() TMap<FPlayerID, int32> Scores;
	UPROPERTY() TSet<int32> Opened;
	UPROPERTY() int32 Total = 0;

	COMMAND(WithSender) void Score(FPlayerID Sender)
	{
		Scores.FindOrAdd(Sender)++;
		Recent.Add(Match::Tick());
		if (Recent.Num() > 5) Recent.RemoveAt(0);
		Opened.Add(Scores[Sender]);
	}

	SIMULATE() void Tally()
	{
		Names.Sort();                                            // "Alpha", "beta", "zeta" on every machine
		Total = 0;
		for (const auto& [Player, Points] : Scores) Total += Points;   // in the order the keys were added
		if (Opened.Contains(3) && !Names.Contains(TEXT("three"))) Names.Add(TEXT("three"));
	}
};
```

## What you can call

`TArray<T>`, `TMap<K, V>` and `TSet<K>` by their own names, with `UPROPERTY`, and `Algo::` over them.

| Collection | What works |
|---|---|
| `TArray<T>` | `Num`, `IsEmpty`, `IsValidIndex`, `[I]`, `Last`, `Top`, `Add`, `AddUnique`, `AddDefaulted`, `Emplace`, `Push`, `Pop`, `Insert`, `Append`, `+=`, `Remove`, `RemoveSingle`, `RemoveAt`, `RemoveAtSwap`, `RemoveAll`, `Empty`, `Reset`, `Init`, `SetNum`, `Swap`, `Contains`, `Find`, `FindLast`, `FindByKey`, `FindByPredicate`, `IndexOfByPredicate`, `ContainsByPredicate`, `FilterByPredicate`, `Sort`, `StableSort`, `==`, `for (T& One : Items)` |
| `TMap<K, V>` | `Num`, `IsEmpty`, `Contains`, `Add`, `Emplace`, `[Key]`, `Find`, `FindRef`, `FindChecked`, `FindOrAdd`, `FindKey`, `Remove`, `RemoveAndCopyValue`, `Append`, `Empty`, `Reset`, `GetKeys`, `GenerateKeyArray`, `GenerateValueArray`, `KeySort`, `ValueSort`, `FilterByPredicate`, `CreateIterator`, `for (auto& [Key, Value] : Map)` |
| `TSet<K>` | `Num`, `IsEmpty`, `Contains`, `Add`, `Remove`, `Empty`, `Reset`, `Union`, `Intersect`, `Difference`, `SymmetricDifference`, `Includes`, `Append`, `Array`, `Sort`, `for (K One : Set)` |
| `Algo::` | `AllOf`, `AnyOf`, `NoneOf`, `CountIf`, `Find`, `FindBy`, `IndexOf`, `MinElementBy`, `MaxElementBy`, `Accumulate`, `TransformAccumulate`, `Transform`, `CopyIf`, `ForEach`, `Sort`, `SortBy`, `Reverse` and their like |

Those that take a lambda take one written there, a function or a field (`Algo::SortBy(Slots, &FSlot::Weight)`). `T&`, a pointer
from `Find` and a loop's `auto&` are the item itself, as in C++: what you change by one is changed in the array.

A key is a whole number, an `FString`, an enum, an `FPlayerID`, an `FIntPoint`, an `FIntVector` or a pointer to a simulated Actor.
A Blueprint's array, map and set nodes are the same functions.

## Where it differs

Nothing a simulated game does can stop a tick with an exception, and nothing touches memory it shouldn't. Where the
language would throw or fail, the match goes on by one rule: a read past the end of a list, or of a key that isn't
there, gives the type's zero, and a write past the end does nothing.

- `Items[I]` past the end, `Map[Key]` of a key that isn't there and `Pop()` of an empty array are where Unreal's own checks stop the
  game: the match reads the type's zero.
- A `TMap`'s `FString` key is matched by its case, where Unreal's takes `"Ann"` and `"ann"` as one.
- `Reserve` and `Shrink` do nothing: the match keeps room by itself.

**Order.** A map and a set go through their keys in the order they were added, always, on every machine.

Unreal's does the same until something is removed. `KeySort` puts a map in the order you want.

**What is in a collection isn't blended between ticks.** A frame sees its latest tick, so a position kept in a list moves in
steps on screen. Make each thing that moves [a simulated object of its own](views.md#motion-between-ticks-is-drawn-for-you),
and it's drawn smoothly with no code of yours.

**Sorting** is stable: equal elements keep their order. Text is sorted ordinally, by each character's number in
Unicode, the same on every machine: every capital comes before every small letter, so `"Banana"` comes before
`"apple"`.

An `FString`'s own order ignores case, as in Unreal: `"apple"` comes before `"Banana"`. Unreal's `Sort` isn't stable, and the
match's is, so `Sort` and `StableSort` are the same there.

## What is refused, and what to write

| You write | Why | Write instead |
|---|---|---|
| `TMap<float, int32>`, a struct as a key | two machines must agree which keys are the same one | a key of the kinds above: `FMath::RoundToInt(X)`, an `FIntVector` |
| `const FSlot* Best` kept in a field | an item has no address the match could send | its index, or its key |
| `Items.GetData()`, `Heapify`, `SetNumUninitialized` | the match plans its own memory | `Items[I]`, `Sort`, `SetNum` |
| `TArray<TArray<int32>>` as a `UPROPERTY` | Unreal refuses it too | a `USTRUCT` with the inner array |
| a list changed in `Tick` or a widget | it would change this machine's copy | a [command](commands.md) |

Every message names the line and says what to write.
