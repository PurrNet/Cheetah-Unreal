<!-- Written by the framework's docs tool from its shared page testing.md: edit that page and write it again, not this file. -->

# Testing your game

A test plays the match as a player would: it starts the match, presses keys, lets ticks run and reads what the match
did. The match runs the same way in a test as in Play, so what a test reads is what a player gets.
The web examples use the starter's `Runner`. The other examples play [the arena shooter](shooter.md).

A test is one of Unreal's **Automation Tests**: it opens your level, starts Play, presses keys and reads your Actors'
fields. Starting Play builds the match first, as the Play button does.

## A test that plays the level

The test uses the editor, so the game's module needs it in an editor build. In `Source/Arena/Arena.Build.cs`:

```csharp
if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("UnrealEd");
```

```cpp
#include "ArenaPlayer.h"

#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerInput.h"
#include "Misc/AutomationTest.h"
#include "PurrMatch.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "Tests/AutomationEditorCommon.h"

// This machine's player, null until the match has them
static AArenaPlayer* FindMine()
{
	if (!GEditor->PlayWorld) return nullptr;
	for (TActorIterator<AArenaPlayer> It(GEditor->PlayWorld); It; ++It)
	{
		if (It->IsOwner()) return *It;
	}
	return nullptr;
}

static void SendKey(const FKey& Key, EInputEvent Event)
{
	APlayerController* Player = GEditor->PlayWorld->GetFirstPlayerController();
	Player->PlayerInput->InputKey(FInputKeyEventArgs(nullptr, INPUTDEVICEID_NONE, Key, Event, 1.0f, false, 0));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaMoves, "Arena.HoldingDMovesTheOwner", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaMoves::RunTest(const FString& Parameters)
{
	// Each line below waits its turn, over as many frames as it takes
	const TSharedRef<FVector> From = MakeShared<FVector>();
	AddCommand(new FEditorLoadMap(TEXT("/Game/Arena")));
	AddCommand(new FStartPIECommand(false));
	AddCommand(new FUntilCommand([] { return FindMine() != nullptr; }, [this] { AddError(TEXT("no player came in")); return true; }, 30));
	AddCommand(new FFunctionLatentCommand([this, From]
	{
		if (const AArenaPlayer* Mine = FindMine())
		{
			TestEqual(TEXT("a new player's health"), Mine->Health, 3);
			*From = Mine->GetActorLocation();
			SendKey(EKeys::D, IE_Pressed);
		}
		return true;
	}));
	AddCommand(new FUntilCommand([From] { return FindMine() && FindMine()->GetActorLocation().Y > From->Y + 100; }, [this] { AddError(TEXT("holding D moved nobody")); return true; }, 5));
	AddCommand(new FFunctionLatentCommand([] { SendKey(EKeys::D, IE_Released); return true; }));
	AddCommand(new FEndPlayMapCommand());
	return true;
}

#endif
```

- **The Actors show the match**: read their fields and their places. What a frame shows can be a tick the server hasn't
  confirmed; `IsVerified` events and `UPurrMatch::GetTick()` are the match's own.
- **The match** is the game instance's `UPurrMatch`:
  `GEditor->PlayWorld->GetGameInstance()->GetSubsystem<UPurrMatch>()`. It opens, joins, saves and loads.
- **The project's [start flags](network.md#what-starts-a-match) start the test's match**, as when you press Play. With
  **Hosting Mode** at **Consensus** or **Player Hosted**, that is in this computer's test room, over the internet. To test
  alone, clear them and call `UPurrMatch::Start()` after `FStartPIECommand`.
- **An error in the Output Log fails the test**, Cheetah's among them, and so what the desync check finds does.
- **An action of Enhanced Input** is pressed by its key as above, or by
  `InjectInputForAction` of the player's `UEnhancedInputLocalPlayerSubsystem`.

## Running them

In the editor: **Tools > Session Frontend > Automation**. From a command line, with the project's C++ built:

```
UnrealEditor-Cmd Arena.uproject -ExecCmds="Automation RunTests Arena; Quit" -TestExit="Automation Test Queue Empty" -RenderOffScreen -unattended -nosound -log
```

A test's name begins with what it's asked for: `RunTests Arena` runs each `Arena....`. The log has `Result={Success}` or
`Result={Fail}` for each, and `-ReportExportPath=<folder>` writes them as JSON.

## Two machines

A process runs one match, so two players are two processes of the same project, not two windows of one Play. Press Play
once in the level, which builds its match, then start each as a game:

```
UnrealEditor Arena.uproject /Game/Arena -game -windowed -ResX=960 -ResY=540
```

With the start flags as they are, both are in this computer's test room and show both players. Or one calls
`UPurrMatch::Open(7777)` and the other `ConnectTo("127.0.0.1", 7777)`, from a menu's buttons for example, with no room
between them.

## Find what doesn't agree: the desync check

Two machines that disagree are corrected by the server, which a player sees as a jump. The desync check runs every
tick twice and names the field that came out otherwise. A game whose simulated code is right has none. It costs time,
so turn it on to look for something, or in a test: code that isn't the same on every machine shows up there
before it shows up between two.

```cpp
Match->SetDesyncCheck(true); // each tick runs twice, and the Output Log names the field that came out otherwise
```

`Match` is the game instance's `UPurrMatch`. **Project Settings > Plugins > PurrNet Cheetah > Desync Check** starts every
match with it. A Shipping game has none.

## Save and restore the match

A checkpoint saves the host's world as bytes. Loading it starts a new session on this machine with that
world and the player who saved it. **Session ticks start at zero.** For example, a timer stored in the
world keeps its saved value, even if the session has only run for two ticks since loading.

```cpp
TArray<uint8> Checkpoint;
FString Said;
bool bSaved = Match->SaveCheckpoint(Checkpoint, Said);      // Said says why where it's false
// ... advance the match and mutate state ...
bool bRestored = Match->LoadCheckpoint(Checkpoint, Said);
```

After a code change, the loader matches fields by name. Check the return value before testing the restored world.

For a direct connection, loading on the host ends the old connection. Test that the guest disconnects,
open the restored match again, then reconnect the guest. Compare a saved field on both machines after
the guest joins.

**One boat per player number**

Save with two players and one boat each. Load on the host and check **before reopening**.
Only the saving player is in the new session, but both boats and their owner numbers are
still in the world. The load sends no `PlayerLeft` for the absent guest. Counting boats
cannot tell you who is connected.

A new guest can get the old number, and their join has `bRejoined`, the second parameter of an `ON(PlayerJoined)` method, true whoever they are
([Who comes back to a saved match](saved.md#who-comes-back-to-a-saved-match)). If every join spawns a boat, both
peers can now see three boats with owners 1, 2 and 2. For shared boats that anyone in the same slot may
use, check for that slot's boat before spawning. If the guest gets a different number,
the old boat stays in the world until your game retires or reassigns it.

When number 2 joins again, check on both peers that there are two boats, one per owner,
and that boat 2 kept its saved seat. For private characters or inventory, keep the match
closed until you have removed guest control of saved objects. Verify a stable account ID
before granting control again. A reused player number cannot identify a returning person.

Both are Blueprint nodes of the **Purr Match** subsystem too. After `LoadCheckpoint` the level's Actors show the saved match from
the next frame. To keep it on disk, put the bytes in a `USaveGame` ([Saving a match](saved.md#saving-the-match-to-disk)).

## Play at a packaged game's speed

Play compiles your simulated code in pieces, so an edit is quick. Most of it runs as fast as in the finished game, but
some calls between your files are slower. To see how fast the match really is, press the orange button beside Unreal's Play
button, **Play Optimized**. It glows for as long as you're playing optimized. Press it again to stop.

- A change to your code takes several seconds longer to compile, so use Unreal's own Play button while you work on the
  game.
- `VIEW_CALL()` methods and the rest of your C++ and Blueprints still run in the editor. Package the game to measure those.

## Go on where you stopped

Play starts the match from its start. While you tune one place in the game, turn on **Editor Preferences > Plugins >
PurrNet Cheetah > Resume the match in the next Play**: the next Play goes on from where you stopped the last one, with your
code as it is now. It starts from the start once you move or change what's placed in the level, and says so. **Discard Saved
Match**, in the same place, starts the next Play over. Only a match of this machine's own is kept, not one that others could
join: set **Hosting Mode** to **Single Player** while you use it.

## Recording, replaying and going back in time

On the machine that runs the match, the runner can record every tick, show an earlier one again, and replay a
recording while it checks that each tick comes out the same: the world after each replayed tick has the hash it had
when it was played.

To pause gameplay for everyone, use the [match time scale](time-scale.md). Time Travel controls
only this machine. A guest inspecting an earlier tick can fall behind while the host keeps playing.

Compare hashes across machines only for the same verified tick of the same full world. With visibility filtering,
the server holds private state and each player can have a different world. Compare the public fields that should
agree and check separately that private data stays hidden. A zero live hash is insufficient evidence of agreement.
Pause and select a tick kept by both machines before reading the hash.

The editor's window for it is **Tools > Cheetah Time Travel**, while you play: pause, step, drag back, go on from an earlier
tick, and save or open a recording. A test does the same through `UPurrMatch`:

```cpp
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "PurrMatch.h"

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Tests/AutomationEditorCommon.h"

static UPurrMatch* FindMatch()
{
	const UWorld* World = GEditor->PlayWorld;
	return World && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UPurrMatch>() : nullptr;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaReplays, "Arena.TheMatchReplaysTheSame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaReplays::RunTest(const FString& Parameters)
{
	const TSharedRef<uint64> Played = MakeShared<uint64>(0);
	// Ends the test's wait with the error it says
	const auto Fail = [this](const TCHAR* Why) { return [this, Why] { AddError(Why); return true; }; };
	AddCommand(new FEditorLoadMap(TEXT("/Game/Arena")));
	AddCommand(new FStartPIECommand(false));
	AddCommand(new FUntilCommand([] { return FindMatch() && FindMatch()->GetTick() > 120; }, Fail(TEXT("no match ran")), 30)); // play something
	AddCommand(new FFunctionLatentCommand([this, Played]
	{
		UPurrMatch* Match = FindMatch();
		if (!Match || !TestTrue(TEXT("the match pauses"), Match->SetPaused(true))) return true;
		Match->ShowTick(Match->GetTravel().Last);
		*Played = Match->GetTravel().Hash;                        // the world after the last tick
		const FString File = FPaths::ProjectSavedDir() / TEXT("test.purrrec");
		FString Why;
		TestTrue(TEXT("it's saved from its start"), Match->SaveRecording(File));
		TestTrue(TEXT("it opens"), Match->Replay(File, Why));     // Why says why it didn't
		Match->ShowTick(Match->GetTravel().Last);
		return true;
	}));
	AddCommand(new FUntilCommand([] { return FindMatch() && FindMatch()->GetTravel().Checked == FindMatch()->GetTravel().Last; }, Fail(TEXT("the replay stopped")), 30));
	AddCommand(new FFunctionLatentCommand([this, Played]
	{
		UPurrMatch* Match = FindMatch();
		if (!Match) return true;
		const FPurrTravel Is = Match->GetTravel();
		TestEqual(TEXT("the first tick that came out otherwise"), Is.Differs, 0);
		TestEqual(TEXT("the first tick this build couldn't replay"), Is.Unreadable, 0);
		TestEqual(TEXT("the last tick's world"), Is.Hash, *Played);
		Match->EndReplay();                                       // back to the match, paused where it was
		Match->SetPaused(false);
		return true;
	}));
	AddCommand(new FEndPlayMapCommand());
	return true;
}

#endif
```

**Editor Preferences > Plugins > PurrNet Cheetah > Keep Seconds** (10) is how many seconds of the latest ticks show at once; the
window sets it too. Earlier ones are made again from the match's start, which takes longer. A packaged game keeps nothing
until it calls `KeepTicks(Seconds)`, once its match runs.

| Call | What it does |
|---|---|
| `SetPaused(true)`, `SetPaused(false)` | stops the match at its latest tick, and lets it go on. While a recording shows: stops and plays it |
| `StepTick()` | one tick on |
| `ShowTick(Tick)` | shows the world after `Tick` ticks, from `GetTravel().First` to `GetTravel().Last` |
| `ContinueFromHere()` | the match goes on from the tick shown, and the ticks after it are gone |
| `SaveRecording(File)` | writes the match's recording to a `.purrrec` file |
| `Replay(File, Why)` | shows a recording from its first tick, paused; the match waits. `Why` says why it can't |
| `EndReplay()` | back to the match, paused where it was |

Each but `EndReplay()` returns `false` when it can't be done. `GetTravel()` says where it is:

| Field | What it is |
|---|---|
| `State` | `Off` (nothing is kept), `None` (no match it can pause: `Why` says why), `Live`, `Paused` or `Replay` |
| `First`, `Last`, `Shown` | the first and last tick that show, and the one shown |
| `Kept` | the first tick that shows at once |
| `Hash` | the hash of the world shown |
| `Checked` | replaying: how many ticks were made again and compared |
| `Differs` | ...the first tick whose world wasn't the recording's, 0 for none. `Expected` and `Got` are its two hashes |
| `Unreadable` | ...the first tick this build couldn't replay, 0 for none |
| `OtherBuild` | the recording is from a build with other simulation code (1) or other data (2, whose ticks aren't checked) |

### Continue from an earlier tick

Continuing cuts off later history and resumes play from the selected world. The server keeps counting
ticks it has already processed. The verified tick can therefore be ahead of the latest tick in the
history, even in a solo test. Use the history's own range when selecting a snapshot.

When the host continues from an earlier tick, guests receive the replacement world and start a new
history there. If both machines see the whole world, compare hashes at the same history tick after
the jump, once both machines have confirmed it.

For a two-peer race test, have the host cut back to before the finish. Wait for the connected
guest to show the unfinished race before finishing again. Check that each peer shows one trophy
even if its verified handler has run twice. Rejoin from a fresh client and check the trophy in
match state without waiting for a past event. If the players have different visibility, compare
the public result and check each player's private fields separately.

To test this without exporting a recording, start a solo match with history enabled from the start.
Use a section with no player input or commands.

1. Pause at history tick 295. Show tick 270, wait for that snapshot and save its nonzero hash.
2. Show tick 175, wait for it to appear and continue from there. Check that the old future is gone.
3. When the history reaches 295 again, pause and compare the hash at 270. With identical inputs and
   no intervening edits it should match. The server can now report verified tick 415 because it also
   processed the 120 discarded ticks.

With players of other machines in the match, pausing stops only what this machine shows: the match goes on behind it,
and resuming shows its latest tick.
