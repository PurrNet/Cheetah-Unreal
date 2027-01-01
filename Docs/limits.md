<!-- Written by the framework's docs tool from its shared page limits.md: edit that page and write it again, not this file. -->

# Known limits

What PurrNet Cheetah doesn't do yet, and what to do instead. Simulated code that uses something the match can't run is
refused before Play, at its line, with what to write. This page is for what you want to know before you choose it.

## Where your game runs

- **Packages are for Windows and Linux, x64.** Mac is written for and hasn't been run: if something fails there,
  [report it](https://github.com/PurrNet/Cheetah/issues). There is nothing for Android, iOS, consoles or the web.
- **Unreal Engine 5.6 to 5.9**, with Visual Studio's C++ compiler on Windows: the plugin comes as source and Unreal
  compiles it in your project. 5.8 and 5.9 are tested on Windows and Linux, 5.6 and 5.7 on Linux only.

## Online play

- A room nobody hosts takes 2 to 64 players, each within about 400 ms of its region.
  [What a room takes](consensus.md#what-a-room-takes) has the whole list.
- In such a room every machine has the whole match, so a changed game could read what a player shouldn't see. For
  [hidden state](visibility.md) use a player host or a dedicated server.
- Everybody in a match runs the same build. A changed simulation is a new build for all of them.

## Movement and physics

- **Physics isn't your engine's own.** The match steps Box3D, which gives every machine the same result. Weights, friction
  and stacking feel close to your engine's and aren't equal to them: tune by playing. [Physics](physics.md) has the
  differences.
- **The match can slow down and pause, and can't run faster** than real time.

## Code that never ends

In the editor and in development builds, a loop that goes on for 10 seconds, or a function that keeps calling itself, ends
the match with an error that says where it is. So does an endless chain of events. Change what the loop waits for and
play again: nothing has to be restarted. A release build doesn't look for this, so it stays stuck there. Work that really
takes that long goes over several ticks.

## In Unreal

- **Each level is a match of its own.** A player joins by code from the level the match plays, or from a menu level. Joining
  from another gameplay level isn't there: open a menu first.
- **No Box2D.** Hold 3D bodies in a plane, with **Project Settings > Physics > Default Degrees of Freedom** or a Purr
  Body's **Plane**, and a character with its movement's **Constrain to Plane**. The collision of Paper2D's sprites and tile
  maps works with it.
- **Purr Character Movement walks, jumps and falls.** It doesn't swim or fly, and `ACharacter` itself isn't simulated: put
  its Mesh and Animation Blueprint on a simulated Actor.
- **Characters go around each other by Use RVOAvoidance.** Detour Crowd (`UCrowdFollowingComponent`) isn't simulated: tick
  [Use RVOAvoidance](navigation.md#going-around-each-other) instead.
- A World Partition level is in the match whole. The match doesn't stream it by distance.
- One local player a machine: no split screen.
- Simulated C++ takes no pointers to values, `TOptional`, `TFunction`, or templates of your own.
- Motion Matching and Linked Anim Layers aren't read by the match.
