<!-- Written by the framework's docs tool from its shared page who-joins.md: edit that page and write it again, not this file. -->

# Who may join a match

Out of the box anyone who has your game can join a match. To let in only people you know (a Steam account, a login, a
password), write one class with two halves. The **joining machine** makes a proof, and the **machine that hosts** checks
it and returns the player's account, or why they can't join.

That takes a machine that hosts, and rooms have none by default. Set **Project Settings > Plugins > PurrNet Cheetah > Hosting
Mode** to **Player Hosted**, or run a [dedicated server](network.md#dedicated-servers).

```cpp
#pragma once

#include "CoreMinimal.h"
#include "GenericPlatform/GenericPlatformHttp.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Internationalization/Regex.h"
#include "MatchAuthenticator.h"
#include "SteamAuth.generated.h"

UCLASS()
class USteamAuth : public UMatchAuthenticator
{
	GENERATED_BODY()

	// On the machine that joins
	virtual void GetClientPayload_Implementation() override
	{
		SteamTickets::ForWebApi(TEXT("mygame"), [this](const FString& Ticket) { SendPayload(Ticket); });
	}

	// On the machine that hosts
	virtual void ValidateClientPayload_Implementation(const FString& Ticket, FJoiningPlayer Player) override
	{
		const FString Key = FPlatformMisc::GetEnvironmentVariable(TEXT("STEAM_KEY"));
		auto Request = FHttpModule::Get().CreateRequest();
		Request->SetURL(FString::Printf(TEXT("https://api.steampowered.com/ISteamUserAuth/AuthenticateUserTicket/v1/")
			TEXT("?key=%s&appid=480&identity=mygame&ticket=%s"), *Key, *FGenericPlatformHttp::UrlEncode(Ticket)));
		Request->OnProcessRequestComplete().BindWeakLambda(this, [this, Player](FHttpRequestPtr, FHttpResponsePtr Answer, bool bAnswered)
		{
			FRegexMatcher Id(FRegexPattern(TEXT("\"steamid\":\\s*\"(\\d+)\"")), bAnswered ? Answer->GetContentAsString() : FString());
			if (Id.FindNext()) Accept(Player, Id.GetCaptureGroup(1));
			else Deny(Player, TEXT("Steam didn't recognise you."));
		});
		Request->ProcessRequest();
	}
};
```

Name the class in **Project Settings > Plugins > PurrNet Cheetah > Authenticator**, and add `"HTTP"` to the modules in your
`.Build.cs`. In Blueprint, make a class under **Match Authenticator** with the events **Get Client Payload** and **Validate
Client Payload**, which answer with the nodes **Send Payload**, **Fail Payload**, **Accept** and **Deny**.

`SteamTickets::ForWebApi` is yours. With Unreal's Online Subsystem Steam plugin it's
`GetLinkedAccountAuthToken(0, TEXT("WebAPI:mygame"), ...)` of the subsystem's `GetIdentityInterface()`, whose delegate gets the
ticket in `TokenString`.

You join matches the same way as before. The proof is sent for you, and a player is in the match only once the check
accepts them.

- **The account is who the player is.** It must be unique to the player and never change, like a Steam ID. Someone who
  returns with the same account gets the same player ID while the match still holds their slot.
- **Don't trust the proof** until you've checked it. Anyone can send anything.
- **Each half may take its time**, up to 30 seconds. The proof is up to 4,096 bytes, and travels encrypted.
- If the check throws, the player is refused and the error is in the host's log.
- When you open a room with an authenticator, your own player makes a proof and your game checks it locally
  before anyone can join. If refused, you hear a denied disconnect with the reason. A match you were playing alone
  keeps running and you can try again. Without an authenticator, opening skips this step.
- A match your machine [runs with no player of its own](network.md#what-starts-a-match) opens without that check. Your
  player is checked if you join it from the same machine, and the match goes on whatever the answer is.

## Recovering a player after host migration

Opening binds the original host's verified account to their existing player. After migration, the new host
checks every returning player's proof again, including the original host's. The same verified account gets
the same player ID, even on a fresh machine, while the last handover still holds that slot.

For example, Ana opens a room as player 1 and Ben joins as player 2. Ana loses her connection.
Ben takes over as player 2. Ana rejoins the same room and presents fresh proof for the same account.
She gets player 1 back if the slot is still hers. Ben remains the host.

Check the game's state separately from the player number. If your leave handler destroyed Ana's
character and cleared her basket, getting player 1 back won't restore either. In a migration test,
give Ana a distinctive item before the disconnect. Check both her ID and the item when she returns.

## When a player number is reused

Cheetah gives a new arrival an unused slot first. Once all slots have been used, it can give away
the eligible slot whose player has been away longest. There is no minimum hold time. In a three-player
room, if player 3 leaves and a fourth account joins, that account can become player 3 immediately.
The old cookie no longer identifies that slot.

A [Consensus room](consensus.md) does the same, but keeps the slot of a player whose connection was lost for two minutes.
Whoever comes back after somebody else got their slot joins as someone new, with another number.

- On leave, release the player's reservations and remove private inventory and permissions attached to
  the player number. The fourth account's join has `bRejoined`, the second parameter of an `ON(PlayerJoined)` method, false, so create a fresh player record
  there ([A player who comes back](events.md#a-player-who-comes-back)). Keep shared progress, like the ferry's
  cargo and route, on the match.
- For progress that belongs to a person across connections, use trusted storage keyed by a verified
  account. The join tells the simulation a player number, and whether its player was in this match before,
  but not their account. Neither a shared password nor a token stored in public match state proves ownership.

## When the same account joins twice

In a match hosted by Cheetah, the host checks the proof **before checking for a free player slot**. A new account
can pass your check and still hear `Full`. Build the roster from player join and leave events, keyed by player ID.
The order in which proofs pass doesn't tell you which player ID each account will get.

The current host keeps their player. A remote attempt to take that slot is denied.
For a guest, if you accept the same account on a second connection while the first is playing, the second takes over the same
player, even in a full match. The match sees no leave or join event for that switch. The host sends the old
connection a kick with the message “Your account joined this match from another connection.” If that packet
doesn't arrive, the old connection can still time out.

To keep the first connection instead, have your login service enforce one active login and deny a second one
in your check. Allow the original login to reconnect. Avoid marking an account as playing just because its
proof passed.

## What the host can see

The check runs on the machine that hosts. **When a player hosts, they have your check's code and everything in it**, so a
key that must stay secret (Steam's publisher key above) belongs on a server you run. Set it in the server's environment,
and never write it in the script. For matches that players host, use a check that needs no key.

The check runs inside the host's game, so it can read what the game holds: a room password the host typed, for one.
Each machine keeps an id of its own as the account, and the joining machine sends it with the password it was given:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "MatchAuthenticator.h"
#include "Misc/ConfigCacheIni.h"
#include "RoomPassword.generated.h"

UCLASS()
class URoomPassword : public UMatchAuthenticator
{
	GENERATED_BODY()

public:
	static inline FString Password;    // your menu sets it: the room's on the host, the one typed on a joining machine

	// On the machine that joins: its own id, a space and the password
	virtual void GetClientPayload_Implementation() override
	{
		FString Id;
		if (!GConfig->GetString(TEXT("Player"), TEXT("Id"), Id, GGameUserSettingsIni))
		{
			Id = FGuid::NewGuid().ToString();
			GConfig->SetString(TEXT("Player"), TEXT("Id"), *Id, GGameUserSettingsIni);
			GConfig->Flush(false, GGameUserSettingsIni);
		}
		SendPayload(Id + TEXT(" ") + Password);
	}

	// On the machine that hosts: the player's game, with the password they gave the room
	virtual void ValidateClientPayload_Implementation(const FString& Payload, FJoiningPlayer Player) override
	{
		FString Id, Typed;
		const bool bKnows = Payload.Split(TEXT(" "), &Id, &Typed) && !Id.IsEmpty() && Typed.Equals(Password);    // == ignores case
		if (bKnows) Accept(Player, Id);
		else Deny(Player, TEXT("Wrong password."));
	}
};
```

- The password travels encrypted to the host alone.
- The password proves only that someone knows the password. Anyone who also knows another player's id can
  take over that player's live connection. For verified identity, use the account returned by a trusted login service.

On a player host, `ValidateClientPayload` runs on the game thread, between frames. It may read the game's Actors and widgets. To
wait for something, return and call `Accept` or `Deny` later, as from a request's callback: a call that blocks stops the
game's frames until it returns.

## On a dedicated server

A dedicated server runs the same class. It has no engine in it, so the build puts a small program beside it that does, and
the server starts that program by itself:

```
my-server(.exe)
my-server.auth/            the program: ship it with the server
my-server.authenticator    names it
```

The build starts your check once and waits until it can answer. One that can't start is a warning that says why: if it only
needs what the server's own machine has (a secret, for example), it starts there. A server whose check can't start on its own
machine says why and lets nobody in.

Environment variables you give the server reach your check. A server built without an authenticator says so and stops,
unless you start the executable with `--anonymous` to let anyone in.

For packaged games the program is your project, packaged with no level in it (about 350 MB, and as long as packaging the
game takes). Unreal does it as the editor goes on, and says when it's done. A server for **Play in the Editor** starts your
editor's own program with no window instead, so it has no `.auth` folder and runs on this machine only.

It's your game's own Game Instance with no level open, so its subsystems, HTTP requests and timers work. An asset is there if
your class names it in its code or its defaults. A Shipping build logs nothing, so set `bUseLoggingInShipping = true;` in your
`.Target.cs` to read your class's log in the server's output.

For a Linux server built on Windows, your Unreal needs to package for Linux: Epic's
[cross-compile toolchain](https://dev.epicgames.com/documentation/en-us/unreal-engine/linux-development-requirements-for-unreal-engine)
and Linux in the launcher's options for your engine. The build can't start a Linux program on Windows, so start that server once
before you ship it. Without them the server is built with a warning, and you can give it a
program of your own that makes the same check, in any language:

```
my-server --port 7777 --authenticator "node check.mjs"
```

The server starts it and writes a line to its standard input for each player that joins, `check <id> <the payload in base64>`.
The program answers with a line on its standard output: `purr-auth accept <id> <the account in base64>`,
`purr-auth deny <id> <what the player reads, in base64>`, or `purr-auth fail <id> ` when the check itself broke: the player
reads that the server couldn't check them. Anything else it prints is in the server's log.

## Show why a join failed

When a machine leaves a match, is removed from one or can't join one, you can show why. This hears all of them, whenever they
happen. For the join you are making, you can also await it: [Know how a join went](network.md#know-how-a-join-went).

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Components/TextBlock.h"
#include "PurrMatch.h"
#include "MenuWidget.generated.h"

UCLASS()
class UMenuWidget : public UUserWidget
{
	GENERATED_BODY()

	UPROPERTY(meta = (BindWidget)) TObjectPtr<UTextBlock> Why;

	virtual void NativeConstruct() override
	{
		Super::NativeConstruct();
		GetGameInstance()->GetSubsystem<UPurrMatch>()->OnDisconnected.AddUniqueDynamic(this, &UMenuWidget::Gone);
	}

	UFUNCTION()
	void Gone(EPurrDisconnectReason Reason, const FString& Message)
	{
		if (Reason == EPurrDisconnectReason::Denied) Why->SetText(FText::FromString(Message));    // "Steam didn't recognise you."
	}
};
```

In Blueprint, get the **Purr Match** subsystem and use **Bind Event to On Disconnected**.

| C#, C++ | GDScript | TypeScript | What happened |
|---|---|---|---|
| `Left` | `LEFT` | `"left"` | This machine left |
| `TimedOut` | `TIMED_OUT` | `"timed-out"` | The host never answered, or stopped. `message` says the address and what to check |
| `WrongBuild` | `WRONG_BUILD` | `"wrong-build"` | The host runs another build of the game. `message` says what differs |
| `ServerLeft` | `SERVER_LEFT` | `"server-left"` | The host left |
| `Failed` | `FAILED` | `"failed"` | The match couldn't start or be found |
| `Ended` | `ENDED` | `"ended"` | The match ended for everyone |
| `Kicked`, `Banned` | `KICKED`, `BANNED` | `"kicked"`, `"banned"` | The host removed this player. `message` is what it said |
| `Full` | `FULL` | `"full"` | The match is full |
| `Closed` | `CLOSED` | `"closed"` | The host closed the match to new players |
| `Denied` | `DENIED` | `"denied"` | The check refused the player. `message` is what it said |

Joining, hosting or starting a match ends the one this machine was in with nothing heard: it isn't a disconnect, so a
menu that writes `message` in a label keeps it. Leaving, a kick, a refused join and a failure are heard, with their
reasons, and a join that fails is heard once, as its failure.

## Good to know

- **A guest disappears without leaving.** In a standalone match the host drops a connected guest after
  the game's [timeout](settings.md), five seconds unless you change it, without hearing from it. Leave explicitly for a prompt disconnect. A test that kills a guest
  process should wait for the game's leave handler and allow extra time for the host to process the timeout.

- **One account in one run of the game.** A game that was in a match as one account, and tries that same match as
  another, is denied until the game starts again.
- Only the proof is encrypted on a plain UDP connection, not the match. The check proves the player to the host, and
  doesn't prove the host to the player.
