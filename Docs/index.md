<!-- Written by the framework's docs tool from its shared page index.md: edit that page and write it again, not this file. -->

# PurrNet Cheetah

PurrNet Cheetah runs your game's code as a deterministic match. Every machine runs the same match, with prediction
and rollback, and the world is checked every tick. You write your engine's own language as you know it: a
class that derives from `ASimulatedActor` is part of the match, and the rest of your code is this machine's, as it always was.

New here? Make [your first game](getting-started.md): install, a first simulated script, Play, and a second machine
joining. Then read [Simulated scripts](scripts.md).

## Start

| Page | What it answers |
|---|---|
| [Your first game](getting-started.md) | Install, a first script, press Play, play with someone |
| [A whole small game](shooter.md) | An arena shooter: players who move and shoot, hits, a score, a HUD and effects |
| [Installing and upgrading](upgrade.md) | The package and `purr` as a pair, and moving to a new version |
| [Known limits](limits.md) | The systems a game runs on, and what isn't there yet in your engine |

| Page | What it answers |
|---|---|
| [Telemetry](telemetry.md) | The anonymous usage data Cheetah sends, and how to turn it off |

## Simulated code

| Page | What it answers |
|---|---|
| [Simulated scripts](scripts.md) | Which class to extend, what is the match's and what is this machine's, what runs each tick, the types a field may have |
| [Spawning, owners and finding objects](spawning.md) | An object for each player, removing it, owners and players, finding objects, parents, teleporting |
| [Commands and ownership](commands.md) | Buttons and menus that change the match, and who may send them |
| [Events](events.md) | Events between objects, the built-in ones, and handlers on this machine |
| [What only this machine shows](views.md) | Animation, sound, UI, and showing or hiding an object, beside the match and never in it |
| [Effects](effects.md) | Particles and sounds made on each machine once the tick has run |
| [Simulated classes under other classes](inheritance.md) | Abstract and virtual classes, overrides, finding every one of a base |
| [The match clock, pausing and slow motion](time-scale.md) | The match's time, and pausing it on every machine |
| [Finishing a match and its result](match-result.md) | Ending the match for everyone, and who won |
| [Waiting in the match's time](coroutines.md) | Waits and timers that agree on every machine |
| [Random numbers](random.md) | Random numbers every machine draws alike |
| [Cheats and developer tools](dev.md) | Inspect a match and send development commands from the console |
| [Lists, maps and sets in match state](collections.md) | Collections in the match, and what each engine takes |
| [Text and numbers](text.md) | Text and numbers written the same on every machine |
| [What this machine saved](saved.md) | A high score or a setting, this machine's and out of the match |

| Page | What it answers |
|---|---|
| [Read-only data assets](scriptable-objects.md) | A `UDataAsset`'s values read in simulated code |
| [Curves](curves.md) | A curve's asset, or one drawn in Details, read in simulated code |

## The world

| Page | What it answers |
|---|---|
| [Input](input.md) | Each player's keys, buttons and sticks, read in the match |
| [Which scenes a match plays](scenes.md) | The scenes a match starts with, loading others, starting a round over |
| [Restarting, the next level, and scenes beside each other](scene-loads.md) | A scene loaded from the match's code on every machine at one tick, each player joining it, an object kept across loads |
| [Physics](physics.md) and [2D physics](physics2d.md) | Bodies, colliders, joints, queries and characters, the same on every machine |
| [Animation the match depends on](animator.md) | Animations every machine agrees on, with their events and bones |
| [Behavior trees](behavior-trees.md) | AI that decides the same on every machine |
| [Navigation](navigation.md) | Agents that walk where you send them, paths over walkable ground, the nearest walkable point |
| [Procedural geometry](geometry.md) | Meshes made in code, and colliders made from them |
| [Endless worlds](chunks.md) | Chunks streamed to the players near them |

## Playing together

| Page | What it answers |
|---|---|
| [Where a match is played](network.md) | Rooms on the relay, your own network, dedicated servers, the host leaving |
| [A game's settings](settings.md) | How fast it ticks, how many play, how clients keep up, host migration |
| [Playing together with Consensus](consensus.md) | A match with no player server |
| [Cheating: what works and what doesn't](cheating.md) | What a cheater can do in your game, and what stops them |
| [Check a finished match](check-match.md) | Who really won, from purrnet.dev instead of a player's machine |
| [Check every match automatically](check-every-match.md) | A call to your server when a match ends |
| [Run the check yourself](run-checks-yourself.md) | Replaying matches on your own machines |
| [Ranked matches: choose who plays](ranked-matches.md) | A pass for each account your matchmaker put together |
| [Who may join a match](who-joins.md) | Your own check of an account or a password |
| [When a join is refused](refused-join.md) | The sentence the joiner reads, and what each means you do |
| [Hiding state from players](visibility.md) | Keeping something from a player so it can't be cheated out |
| [Trying simulation edits together](shared-play.md) | Editing one running match together |
| [Sharing simulation libraries](shared-libraries.md) | One piece of simulation used by several games |

## Making it

| Page | What it answers |
|---|---|
| [Testing your game](testing.md) | Tests that start a match and press keys, the desync check, checkpoints, replays |

| Page | What it answers |
|---|---|
| [Sharing a Windows build](windows-build.md) | The error `0xc0e90002`, and signing a game so Windows runs it |
