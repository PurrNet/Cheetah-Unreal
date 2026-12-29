<!-- Written by the framework's docs tool from its shared page consensus.md: edit that page and write it again, not this file. -->

# Playing together with Consensus

In a Consensus room, **every player is a client**. The relay runs the clock and closes each tick with the
same set of inputs for everyone. Each machine predicts its own actions, then corrects its simulation if
the agreed inputs differ. The person who created the room can leave and everyone else can keep playing.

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

purrnet.dev can play a room's match again, on your project's **Matches** page. It needs a build of the same simulation, made
with your project linked. One build for any platform is enough. If the match's code was changed while it ran, it plays up to
the change.

That build sends us the match's code, compiled and as Purr, so we can validate matches and hotfix broken ones. Nothing else
in your project is sent. If it can't be sent, a warning says why, and your build is still made. Build again to send it.

## When a player's Wi-Fi stalls

A room doesn't wait for a late input, so each player's inputs are sent early enough to arrive in time. On a connection
that stalls now and then, as Wi-Fi often does, they are sent earlier still. Everything that player does then reaches the
others later, not only what was caught in a stall. With 90 ms stalls twice a second, that's about 80 ms later, and about
1 input in 100 is too late instead of 1 in 6. It goes back down once the stalls end. There is no setting for it.

The ping doesn't show this, since it leaves out the time an input waits at the relay. If a player looks late to everyone
while their ping is low, try a cable, or turn off what makes the Wi-Fi stall, such as AirDrop on a Mac.

## What a room takes

- 2 to 64 players, at 1 to 120 ticks a second.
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

After a change, joining the room takes the code it runs now. Someone with the older code is told so, and can join once
they have the change. A built game never changes code.
