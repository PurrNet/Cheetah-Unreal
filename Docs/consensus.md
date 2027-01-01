<!-- Written by the framework's docs tool from its shared page consensus.md: edit that page and write it again, not this file. -->

# Playing together with Consensus

In a Consensus room, **every player is a client**. The relay runs the clock and closes each tick with the
same set of inputs for everyone. Each machine predicts its own actions, then corrects its simulation if
the agreed inputs differ. The person who created the room can leave and everyone else can keep playing.

## Show the room's region

Everyone in a room can read where it is, whether they opened it or joined it by its code:

```cpp
Label->SetText(FText::FromString(Match->GetRegion()));    // "france"
```

In Blueprint it's **Get Region**, on the **Purr Match** subsystem.

- **After a join it can come a moment later** than the room's code, so read it each frame.
- **It's empty in any other match**: your own while no room is open, a Player Hosted one, a dedicated server's and a replay.

## Late joiners

Someone who joins a match under way has to get its state from somewhere. If another player simply sent theirs, a cheater
could send a changed one. So the late joiner's machine plays the match again from its start, in the background and much
faster than it was played, and gets the right one by itself. In a long match that takes a while. You choose what matters
more:

| Late Joiners | What a late joiner does | Good for |
|---|---|---|
| **Checked**, the default | Plays the match from its start. If that would take longer than the **Late Join Limit**, 20 seconds unless you change it, takes a player's copy instead. If two or more players have the same state, takes that right away | Most games |
| **Always Checked** | Plays the match from its start, however long it takes. Never takes a copy | Competitive games |
| **Never Checked** | Takes a player's copy right away | The fastest joins, among friends |

Each player's own game decides, so a cheater who opens the room can't loosen it for the others.

Set it in **Project Settings > Plugins > PurrNet Cheetah**. Code can change it before a join.

For example, a game can always check its ranked matches, and show how far the join is:

```cpp
UPurrMatch* Match = GetGameInstance()->GetSubsystem<UPurrMatch>(); // Blueprint nodes too
Match->SetLateJoiners(EPurrLateJoiners::AlwaysChecked);
Match->Join(Code);

// Each frame: 0 to 1, and 1 once this player is in
Bar->SetPercent(Match->GetJoinProgress());
```

With **Always Checked**, a join can fail, and the player [is told why](who-joins.md#show-why-a-join-failed):

- **The match has gone on too long.** The relay keeps a match's inputs for hours, not forever: about two and a half hours
  for 16 players who aim all the time, and many more with fewer players or with keys alone.
- **Their machine is too slow** to ever catch up with the match.

## Watch a match again

purrnet.dev can play a room's match again, on your project's **Matches** page. It needs the simulation of the build that was
played, which is sent for you when you make a build with your project linked: the match's code and the data it reads,
never your art, view code or source files. One build for any platform is enough. A match you play while developing can't
be watched until you make a build of the same simulation. If its code was changed while it ran, it plays up to the change.

If the file can't be sent, a warning says why, and your build is still made. Build again to send it.

## When a player's Wi-Fi stalls

A room doesn't wait for a late input, so each player's inputs are sent early enough to arrive in time. On a connection
that stalls now and then, as Wi-Fi often does, they are sent earlier still. Everything that player does then reaches the
others later, not only what was caught in a stall. With 90 ms stalls twice a second, that's about 80 ms later, and about
1 input in 100 is too late instead of 1 in 6. It goes back down once the stalls end. There is no setting for it.

The ping doesn't show this, since it leaves out the time an input waits at the relay. If a player looks late to everyone
while their ping is low, try a cable, or turn off what makes the Wi-Fi stall, such as AirDrop on a Mac.

A player the relay hears nothing from for the game's [timeout](settings.md), 5 seconds unless you change it, leaves the
match. They're back in it as soon as it hears them again: [When a player's game freezes](network.md#when-a-players-game-freezes).

## What a room takes

- 2 to 64 players, at 1 to 120 ticks a second. Once every seat has had a player, somebody new gets the seat of the one
  who left longest ago ([When a player number is reused](who-joins.md#when-a-player-number-is-reused)).
- Up to 254 bytes of input from each player every tick.
- Players up to about 400 ms from the room's region. Farther away, their inputs come too late to count: they move on
  their own screen and are put back. The machine it happens on warns about it. Pick a region near all the players.
- Nothing that needs a host: [hiding state](visibility.md), [endless worlds](chunks.md),
  [hitting what a player saw](physics.md#hitting-what-a-player-saw) and
  [your own check of who joins](who-joins.md) need a Player Hosted game or a dedicated server.
- No [native functions](native-functions.md) while the match starts.
- C of your own (`extern` functions) that both the match and your frames call has to be thread safe. Whoever joins
  late runs the ticks they missed on another thread, so their game doesn't stutter.
- Every player's machine has the whole match, so a changed game could read what another player should not see.

A game that asks for more hears which limit it met when it opens a room.

## Change the code while you play

Save simulated code in the editor while a room plays on, and the change goes into the match. Alone in a room it's in at
once. With others, it's sent to them ([Shared Play](shared-play.md)): each is asked once, and it goes in for everyone at
the same moment, as soon as each machine has built it. Until then the match plays on with the old code, and after ten
seconds the console says who is missing the change.

A new field or asset isn't sent. It goes in once everyone has it, for example from the same commit.

A room keeps the most players it takes, and Early Inputs once it was opened with them on. A change to those waits until
you leave the room, and the console says so.

After a change, joining the room takes the code it runs now. Someone with the older code is told so, and can join once
they have the change. A built game never changes code.

## Change a value while you play

Change a simulated Actor's variable in Details during Play, and it changes for everyone in the room: each machine makes
the change after the same tick, a moment later, and the variable's `ON_CHANGED` functions run.

It works while everyone in the room plays in the editor. Once somebody joins with a packaged game, the values are gray
until they leave, and **In the Match** in Details says why. They're also gray while you pause the match on your machine.

A packaged game can't join a room where values were changed, and says why. purrnet.dev can't [check](check-match.md)
such a match.
