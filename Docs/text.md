<!-- Written by the framework's docs tool from its shared page text.md: edit that page and write it again, not this file. -->

# Text and numbers in a simulated game

Text your simulated code keeps (a lap's time, a name, a log) is part of the match: the same characters on every
machine, checked every tick. You write it as you do in your language. This page says how numbers are written into
it, and what is refused.

```cpp
UCLASS()
class ALap : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() float Seconds = 0;
	UPROPERTY() int32 Laps = 0;
	UPROPERTY() int32 Points = 0;
	UPROPERTY() FString Time;
	UPROPERTY() FString Board;

	SIMULATE() void Write()
	{
		Seconds += Match::DeltaTime();
		const int32 Minutes = FMath::FloorToInt(Seconds / 60);
		Time = FString::Printf(TEXT("%02d:%06.3f"), Minutes, Seconds - Minutes * 60);    // "01:07.250"
		Board = FString::Printf(TEXT("Lap %02d, %s points, %.1f%% of par"),              // "Lap 03, 12,000 points, 74.7% of par"
			Laps, *FString::FormatAsNumber(Points * 1000), Seconds / 90 * 100);
	}
};
```

**The point is always `.`**, on every machine, whatever language the machine is set to, so every player's match has
the same text. **A number with no format** is written with the fewest digits that read back as the same number:
`0.1`, `2.5`, `3`.

**A half rounds away from zero** where a format cuts decimals: `0.125` with two decimals is `0.13`. What rounds to zero
has no minus sign: `-0.001` with two decimals is `0.00`.

## Number formats

You write it as in Unreal: `FString::Printf`, `FString::FromInt`, `FString::SanitizeFloat`, `+` and `Appendf`.

| Format | Writes | Example |
|---|---|---|
| `%d`, `%i`, `%u` | a whole number | `Printf(TEXT("%d"), 7)` is `7` |
| `%f`, `%.2f` | fixed decimals (`%f` alone is six) | `Printf(TEXT("%.2f"), 3.14159f)` is `3.14` |
| `%x`, `%X` | a whole number in hex | `Printf(TEXT("%X"), 255)` is `FF` |
| `%s`, `%c` | a text, given as `*Name`; one character | `Printf(TEXT("%s"), *Name)` |
| a width, `0`, `-`, `+` | spaces (or zeros after the sign) to the width, on the right with `-`; `+` before a positive | `Printf(TEXT("%05.1f"), -2.25f)` is `-02.3` |
| `%%` | a `%` | `Printf(TEXT("%d%%"), 40)` is `40%` |

`SanitizeFloat` writes the fewest digits (`0.1`, `3.0`), and `FormatAsNumber` puts a `,` between thousands.

**A half rounds away from zero** in the match (`%.1f` of `0.25` is `0.3`), where Unreal's `Printf` writes `0.2`, and what rounds
to zero has no minus sign: `%.2f` of `-0.001` is `0.00`, where Unreal writes `-0.00`.

What an `FString` can do in the match is Unreal's: `Len`, `Contains`, `StartsWith`, `EndsWith`, `Find`, `Left`, `Right`, `Mid`,
`Replace`, `TrimStartAndEnd`, `ToUpper`, `ToLower`, `Split`, `ParseIntoArray`, `Join`, `IsNumeric`, `FCString::Atoi` and the rest. As in
Unreal, `==` and what looks for text ignore case unless you say `ESearchCase::CaseSensitive`. `Len` counts characters, so an
emoji is one, where Unreal counts two.

An `FName` is a name to compare: `UPROPERTY() FName Clan = TEXT("Wild");`, `Clan == TEXT("wild")`, `Clan.ToString()`, `FName(*Text)`,
`IsNone()`, a `TMap`'s key, a command's argument. The match compares its text, so a field that holds one of a few choices is
better an enum. One read back from a map's keys or a set is in small letters: `Wild` comes back as `wild`.

## What is refused, and what to write

| You write | Why | Write instead |
|---|---|---|
| `FString::Printf(*Format, X)` | its places must be known when the game is built | the format written there: `TEXT("%.2f")` |
| `%e`, `%g`, `%*d` | the match's text has no exponents, and a width is a number in the format | `%.2f`, `%5d`, `LeftPad(Width)` |
| `%d` of a `float`, `%f` of an `int32` | a place takes a value of its kind | `FMath::RoundToInt(X)`, or `%.1f` |
| `FText::AsNumber(X)`, `FText::AsPercent(X)` | they write in the machine's own language | `FString::FormatAsNumber(X)`, `Printf(TEXT("%.0f%%"), X * 100)` |
| `Text[0] = 'x'` | a text isn't changed one character at a time | `Text = TEXT("x") + Text.Mid(1)` |

Every message names the line and says what to write.

Text you only show (a label set in a `Tick`, or in a view lambda from what the text is made of) is your
engine's own, with every format it has:

```cpp
void ACar::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	Label->SetText(FText::AsNumber(Speed));   // fine: this machine's, in its own language
}
```
