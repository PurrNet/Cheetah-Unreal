<!-- Written by the framework's docs tool from its shared page network.md: edit that page and write it again, not this file. -->

# Where a match is played

## Hosting Mode

**Hosting Mode** says who runs the match:

| Mode | Who runs the match |
|---|---|
| [**Consensus**](consensus.md), the default | No player: every player is a client, and the match goes on when whoever opened it leaves |
| **Player Hosted** | The player who opened it |
| **Dedicated Server** | [A server you deploy](#dedicated-servers), which players join by its address |
| **Single Player** | This machine alone, with no network. Opening or joining a match says to change the mode |

Pick **Player Hosted** or **Dedicated Server** for a game that needs a host: one that [checks who joins](who-joins.md),
[hides state](visibility.md) or has [endless worlds](chunks.md).

Set it in **Project Settings > Plugins > PurrNet Cheetah > Hosting Mode**.

## What starts a match

A match starts when something starts it: the project's start flags, or your code. With no flag set, pressing Play starts
no match, and no player is spawned: clear them for a game whose menu decides. Leaving a match leaves you in none, until
your code starts another.

The flags are under **Testing** in the same settings:

| Flag | Where it applies |
|---|---|
| **Editor** | Play in the editor |
| **Standalone Game** | The project run as a game: **Standalone Game** in the menu beside Play |
| **Client Build** | A packaged game with a window |
| **Server Build** | A packaged server, or a packaged game that draws nothing |

**Start Server Flags** starts with Editor and Server Build, **Start Client Flags** with Editor, Standalone Game and Client
Build. What they do depends on the mode:

| Mode | Start Server Flags | Start Client Flags |
|---|---|---|
| **Player Hosted** | Hosts the match. With the client flag too it plays in it, and without it the match has no player of this machine's | Joins the match on this computer, or in this computer's test room |
| **Dedicated Server** | In the editor, builds the level's server and runs it while you play | Joins the server at **Server Address** and **Server Port** |
| **Consensus** | Either opens this computer's test room, or joins it | The same |
| **Single Player** | Either starts a match of its own | The same |

A match with no player of this machine's waits for the first player who joins before its first tick, as on a dedicated
server.

They apply to each level your own code opens, unless it asked for a match first. To test two players, press Play, then
pick **Standalone Game** in the menu beside it: both windows are in one match, with no menu and no code. Clear the flags
before you release a game whose menu decides.

## Starting, opening and joining a match

`Session` starts a match of this machine's own, starts one that others can join, joins theirs and leaves. In a match of
your own already, opening lets others into that one. These are plain calls, made from a menu's buttons:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"
#include "PurrMatch.h"
#include "LobbyWidget.generated.h"

UCLASS()
class ULobbyWidget : public UUserWidget
{
	GENERATED_BODY()

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> Room;

	UPurrMatch* Match() const { return GetGameInstance()->GetSubsystem<UPurrMatch>(); }

	virtual void NativeConstruct() override
	{
		Super::NativeConstruct();
		Match()->OnRoomChanged.AddUniqueDynamic(this, &ULobbyWidget::Show);
		Show(Match()->GetRoom());    // it may be in a room already
	}

	UFUNCTION() void Show(const FString& Code) { Room->SetText(FText::FromString(Code)); }    // what others join with

public:
	UFUNCTION(BlueprintCallable) void Host() { Match()->Open(); }                                // others can join, by the room code shown below
	UFUNCTION(BlueprintCallable) void JoinRoom(const FString& Code) { Match()->Join(Code); }     // join the match with that code
	UFUNCTION(BlueprintCallable) void Direct(const FString& Address) { Match()->ConnectTo(Address); }    // join a machine at that address, like "192.168.1.20"
	UFUNCTION(BlueprintCallable) void Leave() { Match()->Leave(); }                              // leave it
	UFUNCTION(BlueprintCallable) void Alone() { Match()->Start(FString()); }                     // a match of this machine's own
};
```

The room is empty until the match is open: show it as it changes, not on the line after the call. Or await the call, below.

A C++ widget needs Unreal's UI module: add `PublicDependencyModuleNames.Add("UMG");` to your game module's `Build.cs`.

### Know how a join went

Joining takes a moment, and can fail. To know how it went, await it. The result says whether this machine is in the match,
and why not in words you can show the player. Opening a match works the same way: it is done once others can join.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"
#include "PurrMatch.h"
#include "JoinWidget.generated.h"

UCLASS()
class UJoinWidget : public UUserWidget
{
	GENERATED_BODY()

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> Line;

	UPurrMatch* Match() const { return GetGameInstance()->GetSubsystem<UPurrMatch>(); }
	void Say(const FString& Text) { Line->SetText(FText::FromString(Text)); }

public:
	UFUNCTION(BlueprintCallable) void Join(const FString& Code)
	{
		Say(TEXT("Joining..."));
		Match()->Join(Code, FPurrSessionDone::CreateWeakLambda(this, [this](const FPurrSessionResult& Result)
		{
			Say(Result.bOk ? FString() : Result.Message);     // "No room with the code K7QF2M is running..."
		}));
	}

	UFUNCTION(BlueprintCallable) void Host()
	{
		Say(TEXT("Opening a room..."));
		Match()->Open(FPurrSessionDone::CreateWeakLambda(this, [this](const FPurrSessionResult& Result)
		{
			Say(Result.bOk ? TEXT("Room: ") + Result.Room : Result.Message);
		}));
	}
};
```

| `FPurrSessionResult` | What it says |
|---|---|
| `bOk` | True once this machine is in the match, or once others can join the one it opened |
| `Message` | Why it failed, in words to show the player |
| `Reason` | Why it failed, [as one of these](who-joins.md#show-why-a-join-failed), for code that acts on it |
| `Room` | The code others join the match with. Empty for a match without one |

In Blueprint, use the nodes **Join Match**, **Open Match** and **Connect To Match**. They go on from **On Joined** (or **On
Opened**), with the **Room**, or from **On Failed**, with the **Message** and the **Reason**.

- **The last call wins.** If the player presses **Join** again before the first one is done, the first ends with the
  reason `Left`.
- **`ConnectTo` takes a callback too**: `Match()->ConnectTo(Address, 7777, Done)`.

### Show who is in the match

A plain script, such as a menu's, isn't simulated, so it can't hear the match's events. `Session` tells it when someone comes
or goes, and lists who is there:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"
#include "PurrMatch.h"
#include "PlayerListWidget.generated.h"

UCLASS()
class UPlayerListWidget : public UUserWidget
{
	GENERATED_BODY()

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> Line;

	UPurrMatch* Match() const { return GetGameInstance()->GetSubsystem<UPurrMatch>(); }

	virtual void NativeConstruct() override
	{
		Super::NativeConstruct();
		Match()->OnConnected.AddUniqueDynamic(this, &UPlayerListWidget::Count);
		Match()->OnPlayerJoined.AddUniqueDynamic(this, &UPlayerListWidget::Changed);
		Match()->OnPlayerLeft.AddUniqueDynamic(this, &UPlayerListWidget::Changed);
		Count();
	}

	UFUNCTION() void Changed(FPlayerID Player) { Count(); }
	UFUNCTION() void Count()
	{
		Line->SetText(FText::FromString(FString::Printf(TEXT("%d playing"), Match()->GetPlayers().Num())));
	}
};
```

| On `UPurrMatch` | When |
|---|---|
| `OnConnected` | This machine is in a match, one of its own too. Everyone there is in the list already |
| `OnPlayerJoined` | Another player joined, after this machine |
| `OnPlayerLeft` | Another player left |
| `OnRoomChanged` | The room's code came, or is empty as nobody can join any more |
| `OnHostChanged` | The host left, and another player's machine runs the match: true if it is this one |
| `OnDisconnected` | This machine left the match, was removed or couldn't join, and [why](who-joins.md#show-why-a-join-failed) |
| `GetPlayers()` | The players in the match, this machine's too. Empty when it is in none |

In Blueprint, get the **Purr Match** subsystem and use **Bind Event to On Player Joined** and the others.

- **A player is told once the host has them**, so nobody is listed and taken back a moment later.
- **A Consensus room has no host**, so nothing says that its host changed.
- **In simulated code**, use the match's own events: [Events](events.md).

In Blueprint they are nodes of the **Purr Match** subsystem: **Open**, **Join**, **Connect To**, **Leave** and **Start**.

These calls work in a menu too, a level with no simulated Actors: give them the level to play
([A menu before the match](scenes.md#a-menu-before-the-match)).

In a Consensus room, `GetRegion()` is [where the room is](consensus.md#show-the-rooms-region).

`GetState()` is `Offline`, `Connecting` or `Connected`, and `IsServer()` says whether this machine runs the match. A guest is
`Connected` with `IsServer()` false. After `Leave` or a refused join this machine is `Offline`, and the Actors stay where they
were. Keep the menu outside the match, so it can show the message and let the player try again. To play alone, call
`Start(FString())`.

The host also decides who stays:

| On `UPurrMatch` | What it does |
|---|---|
| `KickPlayer(Player, Reason)` | Removes a player. They hear `Kicked` and your reason |
| `KickAll(Reason)` | Removes every player on another machine |
| `BanPlayer(Player, Reason)` | Removes a player and keeps them out for the rest of the match |
| `UnbanPlayer(Player)` | Lets a banned player join again |
| `Close()` | Nobody new joins. Players already in it stay |
| `EndMatch()` | Ends the match for everyone |

`Player` is an `FPlayerID`, such as an Actor's `OwnerId`.

Only the machine that runs the match can do these. Anywhere else, in a Consensus room, or for a player who isn't in the match,
the call does nothing and says why.

The Output Log has a warning, like `KickPlayer: another machine runs this match, so this does nothing.` The call returns `false`.

A machine that leaves a match, is removed from one or can't join one hears why: see
[Show why a join failed](who-joins.md#show-why-a-join-failed).

## How many can play

**Project Settings > Plugins > PurrNet Cheetah > Max Players**. 16 unless you change it.

Every machine in a match needs a build with the same number. The game's other settings are in
[A game's settings](settings.md).

## Rooms on PurrNet's relay

Call `Match->Open()` to open a room on PurrNet's relay.

A player anywhere can join with the room code. Nobody needs to forward a port. The match goes through the relay, so
players don't see each other's IP address. They reach it over WebRTC, or over a secure WebSocket where a network blocks
WebRTC.

Until you [link your PurrNet project](link-project.md), Player Hosted rooms are on PurrNet's shared test relay, which is
not for a released game.

`Open()` also listens on port 7777: a machine on the same network, or a player on this one, joins it directly with
`ConnectTo(TEXT("192.168.1.20"))` (`TEXT("127.0.0.1")`), with no relay between them.

- **If another program has the port you give**, players can still join by the room's code. The answer to the call and a
  warning say so.

### Choose the code

A room gets a random code. Give one of your own to open the room players already know about, for example a tournament's:

In C++, `Match->Open(0, TEXT("FRXDAY"))`. In Blueprint, set the **Code** pin of **Open Match**.

- A code has 6 characters: letters and digits, without `I`, `O`, `0` or `1`. Capitals don't matter.
- **Another room can have the code already**: the open fails with `Another room already has the code FRXDAY`. Try another
  code, or open without one for a random code. A code is free again once its room has closed.
- **A chosen code is easier to guess than a random one**, and anyone who has it can join. Don't build it from something
  public, like a player's name. To decide who comes in, use a Player Hosted room and
  [check who joins](who-joins.md). A Consensus room has no host to run that check.
- It's for rooms on PurrNet's relay. On your own network, matches have that network's names.

## Your own network, no relay

Ports and IP addresses are for a local network and for your own servers. To play over the internet, use
[a room code](#rooms-on-purrnets-relay).

Call `Match->Open(9000)` on the host and `Match->ConnectTo(TEXT("192.168.1.20"), 9000)` on the client, using the host's address.
For a test on one machine, [Two machines, headless](testing.md#two-machines-headless) starts two games that meet at `127.0.0.1`.

On the internet, a host behind a router forwards the port (UDP) and gives its public address out by hand: a machine
doesn't know its own.

## The same build on both sides

A match is joined only by a build of the same scripts and scenes: after a change, build the game again. A join that is
refused says why ([When a join is refused](refused-join.md)).

## Joining late

Someone who joins in the middle gets the match as it is at once. Events that happened before they came don't run again
on their machine, so draw what lasts (an open door) from a field, not from an event.

## Returning players and level changes

Keep inventory and the current level in simulated state. A local scene change affects only that machine.

In Unreal, `UGameplayStatics::OpenLevel` in a menu's own code opens a level on that machine. In simulated code it changes the level
on every machine at the end of the tick. See [changing levels](scene-loads.md).

A new account can receive a departed player's number. Clear personal state on leave and verify the
account before restoring saved progress. See [when a player number is reused](who-joins.md#when-a-player-number-is-reused).

## When the host leaves

The match ends for everyone, and each player hears `ServerLeft`, unless host migration is on. Then another player's
machine becomes the host and continues from its last verified world. Players who stay keep their player numbers.
The match receives `PlayerLeft` for the departed host. See [recovering a player](who-joins.md) for what happens
when a guest or the original host comes back.

A clean departure or a disconnect reported by the transport can start the handover immediately.
If the host simply goes silent, connected guests wait for the [timeout](settings.md) (five seconds unless you
change it) after the last message before starting the handover. Reconnecting to the new host takes additional time.

**Project Settings > Plugins > PurrNet Cheetah > Host Migration**. It works in relay rooms, not for a machine joined with
`ConnectTo`.

No player holds the whole world in a game that hides state from players, so host migration doesn't go with
[Visibility](visibility.md) or [chunks](chunks.md).

## When a player's game freezes

Loading a level, compiling shaders or building models can lock the game for seconds. While it's locked it sends
nothing and hears nothing. How long the others wait is the game's [timeout](settings.md), 5 seconds unless you change it.
What a longer freeze does depends on who runs the match:

| Freeze longer than the timeout | In a [Consensus room](consensus.md) | In a match a player hosts |
|---|---|---|
| A guest | Leaves the match for everyone. They're back by themselves as the same player when their game goes on | The host drops them |
| The host | Nobody hosts: like any other player | The guests lose the match, or move to a new host with host migration |

In a Consensus room, the timeout is that of whoever opened the room. The match gets `PlayerLeft` for the frozen player, and
`PlayerJoined` with `bRejoined`, the second parameter of an `ON(PlayerJoined)` method, true when they're back, so [their character can wait for them](events.md#a-player-who-comes-back).
A player whose connection is lost for that long leaves too: joining with the same code gives them their seat back. Pausing
the game in the editor or stopping at a breakpoint is a freeze as well. After two more minutes the room lets them go, and
they have to join again. A player who is alone in the match is never dropped.

After a freeze longer than the timeout in a match with others, that machine logs a warning with how long it lasted. If a
player times out, look for that warning on both machines before you suspect the network or the relay. Shorter
freezes drop nobody, but the player still sees a hitch.

To avoid it, do the heavy work behind a loading screen, **before** you open or join a match.

## Dedicated servers

A dedicated server runs the match with no engine and no player in it, where players reach it.

Open the level it is for and choose **Tools > PurrNet > Build Dedicated Server > For Packaged Games...**, or **For Play in the
Editor...** for a server that the editor's Play joins: the other is refused. The server runs that one level, and a game joins it
while that level plays. Or from a command line:

```powershell
UnrealEditor-Cmd.exe <project>.uproject -run=PurrServer -Map=/Game/Maps/Arena -Out=<path/to/server> [-Play] [-Linux]
```

To test with a server as you make the game, set **Hosting Mode** to **Dedicated Server** and press Play: with **Editor** in
**Start Server Flags** the editor builds the level's server and runs it on this computer while you play, and with **Editor**
in **Start Client Flags** the game joins it. It starts over as the game's code changes. If it stops, the Output Log says why.

A project with an [authenticator](who-joins.md) gets it beside the server, as `<server>.authenticator` and, for packaged games,
`<server>.auth`. Copy them along with the server.

A Linux server can be built on any system. It runs on Ubuntu 20.04, Debian 11 and newer with nothing to install.
After copying it there from Windows, run `chmod +x` on it once.

Start the built executable with `--port <n>`, `--anonymous` (anyone may make and join matches; a game with an
[authenticator](who-joins.md) asks that instead, and needs no `--anonymous`) and `--udp-only` (direct UDP, without a
room on the relay). `--help` lists the rest.

**For one match everybody joins**, start it with `--one-match`: the first player who connects starts the match, and the
others join it, all by the server's address or room alone, with no `/0`.

Without that, a server runs many matches. The first player asks it for one with `/0`, and the others join that match by
the room it names:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "PurrMatch.h"
#include "ServerLobbyWidget.generated.h"

UCLASS()
class UServerLobbyWidget : public UUserWidget
{
	GENERATED_BODY()

	UPurrMatch* Match() const { return GetGameInstance()->GetSubsystem<UPurrMatch>(); }

public:
	UFUNCTION(BlueprintCallable) void First() { Match()->ConnectTo(TEXT("203.0.113.5/0"), 7777); }       // /0 makes a match. GetRoom() then names it
	UFUNCTION(BlueprintCallable) void Others(const FString& Room) { Match()->ConnectTo(Room, 7777); }    // the others, with that name
};
```

A join without `/<match>` gets no match, unless the server runs with `--one-match`.
