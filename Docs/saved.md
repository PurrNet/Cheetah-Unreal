<!-- Written by the framework's docs tool from its shared page saved.md: edit that page and write it again, not this file. -->

# What this machine saved

What a machine saved (a best score, a volume, the last name typed) is that machine's: each player's machine has its
own, and the match is the same on every machine, so the match can't read it. Keep such a value in a member with no `UPROPERTY`,
which is this machine's: the match doesn't keep it, send it or check it. Read and write it in this machine's code,
which reads the match's values too.

```cpp
UCLASS()
class UBestScore : public USaveGame                             // Unreal's own: a file of this machine's
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 HighScore = 0;
};

UCLASS()
class AGameManager : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Score = 0;
	int32 HighScore = 0;                                        // no UPROPERTY: this machine's

	virtual void BeginPlay() override                           // Unreal's, on each machine that shows the Actor
	{
		Super::BeginPlay();
		if (const UBestScore* Saved = Cast<UBestScore>(UGameplayStatics::LoadGameFromSlot(TEXT("Best"), 0))) HighScore = Saved->HighScore;
	}

	virtual void Tick(float DeltaSeconds) override              // Unreal's
	{
		Super::Tick(DeltaSeconds);
		if (Score <= HighScore) return;
		HighScore = Score;
		UBestScore* Save = NewObject<UBestScore>();
		Save->HighScore = HighScore;
		UGameplayStatics::SaveGameToSlot(Save, TEXT("Best"), 0);
	}
};
```

- This machine's code reads the match's values (the score) and writes this machine's fields. A line that only shows,
  such as a label reading "Best: " and the best score, may read the field too.
- The match's own code never reads or writes it: comparing the score with the best score there would make each machine
  decide differently, and is refused at that line with where to write it. Put that test in this machine's code, as
  above; or, to compare as the match sends an event, in a method marked `ON(Event, Local)`, which hears it on this machine and carries
  what it needs on the event.
- Where every machine should have the value (a choice the player saved that changes the game), send it as a command
  from this machine's code: the server takes it into the match, and every machine has it from then on
  ([Commands](commands.md)).

A `USaveGame` holds what this machine saved. `BeginPlay` runs on each machine as Unreal shows the Actor, a machine that joins
the match later too, so every player's screen has its own best score. In a Blueprint, use a variable with **Replication** at
None in Event BeginPlay and Event Tick, and Unreal's own **Save Game to Slot**.

## Saving the match to disk

For a **Continue** button, save the match itself: `SaveCheckpoint` gives it as bytes, which go in a `USaveGame` as anything
else does. It has the match's world, its tick and the player who saved it, and nothing of this machine's own.

```cpp
UCLASS()
class UMatchSave : public USaveGame { GENERATED_BODY() public: UPROPERTY() TArray<uint8> Match; };

// In a widget. Match is GetGameInstance()->GetSubsystem<UPurrMatch>()
void UPauseMenu::Save()
{
	UMatchSave* File = NewObject<UMatchSave>();
	FString Message;
	if (Match->SaveCheckpoint(File->Match, Message)) UGameplayStatics::SaveGameToSlot(File, TEXT("Continue"), 0);
	else Line->SetText(FText::FromString(Message));             // why it can't be
}

void UPauseMenu::Continue()
{
	const UMatchSave* File = Cast<UMatchSave>(UGameplayStatics::LoadGameFromSlot(TEXT("Continue"), 0));
	FString Message;
	if (File && !Match->LoadCheckpoint(File->Match, Message)) Line->SetText(FText::FromString(Message));
}
```

In a Blueprint they are **Save Checkpoint** and **Load Checkpoint** of Purr Match.

- **From a menu**, open the level first and load once `Match->IsRunning()`. The saved match may be in another level by then,
  which opens by itself.
- **Only the machine that runs the match's server saves it.** Others in the match play on. Loading ends the match for them:
  open the room again, and they join it with its new code.
- **A few frames pass** until the Actors show what was loaded, so wait for the state you expect before you send a command.
- **After a code change** fields are matched by name, and some may start again. `Message` says what was dropped, on success
  too. Keep the last save until a new one is written.

## Who comes back to a saved match

A loaded [checkpoint](testing.md#save-and-restore-the-match) starts a session with the player who saved it, and nobody
hears `PlayerLeft` for the others. As each one joins it, the match hears them join with `bRejoined`, the second parameter of an `ON(PlayerJoined)` method, true, since their
player number was in the saved match ([A player who comes back](events.md#a-player-who-comes-back)).

**Only the player who saved it is known to be the same person.** The others get their numbers in the order they join, so a
friend may come back as the player somebody else was, with what that player had. Where that matters, keep what a
person owns by their [account](who-joins.md#when-a-player-number-is-reused), in storage you trust.
