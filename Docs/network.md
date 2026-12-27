<!-- Written by the framework's docs tool from its shared page network.md: edit that page and write it again, not this file. -->

# Where a match is played

This page is about **Player Hosted** games and dedicated servers. By default a room is a
[Consensus room](consensus.md) instead: every player is a client, and the match goes on when whoever opened it leaves.
Pick Player Hosted for a game that needs a host: one that [checks who joins](who-joins.md),
[hides state](visibility.md) or has [endless worlds](chunks.md).

Set it in **Project Settings > Plugins > PurrNet Cheetah > Hosting Mode**.

### Start flags, for testing

Two players can meet with no menu and no code. In the same settings, under **Testing**, tick **Editor** in **Start Server
Flags** and **Standalone Game** in **Start Client Flags**. Press Play, then pick **Standalone Game** in the menu beside
it: both windows are in one match. Clear the flags before you release, so that your menu decides.

Pressing Play starts a match on this machine, with this machine as its host. `Session` opens that match to others,
joins theirs and leaves. These are plain calls, made from a menu's buttons:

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

public:
	UFUNCTION(BlueprintCallable) void Host() { Match()->Open(); }                                // others can join, by the room code shown below
	UFUNCTION(BlueprintCallable) void JoinRoom(const FString& Code) { Match()->Join(Code); }     // join the match with that code
	UFUNCTION(BlueprintCallable) void Direct(const FString& Address) { Match()->ConnectTo(Address); }    // join a machine at that address, like "192.168.1.20"
	UFUNCTION(BlueprintCallable) void Leave() { Match()->Leave(); }                              // leave it
	UFUNCTION(BlueprintCallable) void Alone() { Match()->Start(FString()); }                     // a match of this machine's own again, as Play starts one

	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override
	{
		Super::NativeTick(Geometry, DeltaTime);
		Room->SetText(FText::FromString(Match()->GetRoom()));    // what others join with
	}
};
```

The room is empty until the match is open: show it every frame, not on the line after the call. Or await the call, below.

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

`GetState()` is `Offline`, `Connecting` or `Connected`, and `IsServer()` says whether this machine runs the match. A guest is
`Connected` with `IsServer()` false. After `Leave` or a refused join this machine is `Offline`, and the Actors stay where they
were. Keep the menu outside the match, so it can show the message and let the player try again. To play alone again, call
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

A player anywhere can join with the room code. Nobody needs to forward a port.

Until you link your PurrNet project, Player Hosted rooms are on PurrNet's shared test relay, which is not for a released
game.

1. Make a free project on [purrnet.dev](https://purrnet.dev) and paste its key in **Project Settings > Plugins > PurrNet
   Cheetah > Project Key**.
2. Extract [the PurrNet plugin's zip](https://github.com/PurrNet/Cheetah/releases/latest/download/purrnet-unreal-plugin.zip)
   into `Plugins`, beside `Plugins/Purr`, and open the editor again.
3. Sign in under **Tools > PurrNet > PurrNet Packages**. Packaging then registers each build with your project.

`Open()` also listens on port 7777: a machine on the same network, or a player on this one, joins it directly with
`ConnectTo(TEXT("192.168.1.20"))` (`TEXT("127.0.0.1")`), with no relay between them.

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
| A guest | Stays in, and catches up. If the room does lose them, joining with the same code gives their seat back | The host drops them |
| The host | Nobody hosts: like any other player | The guests lose the match, or move to a new host with host migration |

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

A project with an [authenticator](who-joins.md) gets it beside the server, as `<server>.authenticator` and, for packaged games,
`<server>.auth`. Copy them along with the server.

A Linux server can be built on any system. It runs on Ubuntu 20.04, Debian 11 and newer with nothing to install.
After copying it there from Windows, run `chmod +x` on it once.

Start the built executable with `--port <n>`, `--anonymous` (anyone may make and join matches; a game with an
[authenticator](who-joins.md) asks that instead, and needs no `--anonymous`) and `--udp-only` (direct UDP, without a
room on the relay). `--help` lists the rest.

The first player asks the server for a match with `/0`, and the others join that match by the room it names:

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

A join without `/<match>` gets no match.
