<!-- Written by the framework's docs tool from its shared page match-result.md: edit that page and write it again, not this file. -->

# Finishing a match and its result

A match says what it came to in its **result**: who won, the scores, the laps. Simulated code fills it in as the match
goes on and then finishes the match. Once it's over every machine can still read the result, so a winner screen shows
the same thing everywhere.

Derive one `USTRUCT` from `FMatchResult`, with whatever your game needs. `Match::Result<FRaceResult>()` is the match's.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Racer.generated.h"

USTRUCT(BlueprintType)
struct FRaceResult : public FMatchResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite) FPlayerID Winner;
	UPROPERTY(BlueprintReadWrite) TMap<FPlayerID, int32> Laps;
};

USTRUCT() struct FLapDone : public FMatchEvent { GENERATED_BODY() };  // Your finish line sends it to the racer

UCLASS()
class ARacer : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Lap = 0;

	ON(LapDone) void CountLap()
	{
		Lap++;
		Match::Result<FRaceResult>().Laps.Add(OwnerId, Lap);     // The standings, as the match goes on
		if (Lap < 3 || Match::Result<FRaceResult>().Winner != FPlayerID()) return;
		Match::Result<FRaceResult>().Winner = OwnerId;
		Match::Finish();                                         // This tick is the match's last
	}
};
```

- **It's the match's own state.** It's predicted, corrected and the same on every machine, like any simulated field.
- **Set it in any tick.** What it holds as the last tick ends is the final result.
- **A match that never finishes** keeps the standings it had: the host left, or the room closed.
- **A game has one result.** Put everything in it that means something once the match is over: players, numbers, text,
  enums, and lists and maps of them. An object of the match is gone by then, so storing one is refused. Store its player.
- **Store facts, not rewards.** Who placed where is the match's to say. How many coins that gives is your backend's.

## The winner screen

Code outside the simulation reads the result during the match and after it, until this machine's next match starts.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"
#include "Racer.h"
#include "WinnerScreen.generated.h"

UCLASS()
class UWinnerScreen : public UUserWidget
{
	GENERATED_BODY()
public:
	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> Line;

	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override
	{
		Super::NativeTick(Geometry, DeltaTime);
		const int32 Winner = Match::Result<FRaceResult>().Winner.Number;
		Line->SetText(Winner ? FText::FromString(FString::Printf(TEXT("Player %d wins"), Winner)) : FText());
	}
};
```

In Blueprint, both nodes are under **Cheetah > Match**, for a C++ result with `BlueprintType` or a Structure you made in the
editor:

- **Set Match Result (Race Result)** in a simulated graph sets it.
- **Get Match Result (Race Result)** reads it in any graph. In a simulated graph, wire it to **Set members in Race Result** to
  change one part and leave the rest.

During the match a machine reads what it predicts, so a very close finish can show one winner for a moment and then the other.
Once the match is over the result doesn't change.

## The last tick

Finishing marks the current tick as the match's last. The rest of the tick still runs: later code can still count a
score or change the winner, and finishing again in that tick does nothing more. If a correction undoes a predicted finish,
the match goes on.

- **The match ends for everyone**, the host too, with the disconnect reason `Ended`.
- **Every player gets the last tick first.** With players on other machines, the host waits until each has it, a second
  at the most. A player who lost the connection before that keeps the result as they last had it.
- **For a rematch in the same session**, don't finish. Set a flag that the round is over, stop taking gameplay input and
  keep the match running while the players look at the result. Finish when you're ready to close the session.
- **Before you grant competitive rewards**, check the result yourself. A player who hosts runs the match on their own
  machine. [Your server can find out](ranked-matches.md) who won a Consensus match.
- A game split across [shards](settings.md) can't finish a match this way.
