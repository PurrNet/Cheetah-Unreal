<!-- Written by the framework's docs tool from its shared page upgrade.md: edit that page and write it again, not this file. -->

# Installing and upgrading

The package and the `purr` command go together: `purr` builds your game, and each version of the package fits one
version of it. A released package downloads its own `purr` the first time it's needed, and the build waits for it.
Each version is kept in its own folder under your local application data (`PurrNet/Cheetah/purr/`), so projects on
different versions don't get in each other's way, and a Unity, a Godot and a web project of one version share it.

## Installing

You need Unreal Engine 5.6 to 5.9 and its C++ build tools (on Windows, **Game development with C++** in the Visual Studio
Installer), since a plugin comes as source.

1. Close the editor. Beside your `.uproject`, make a `Plugins` folder where there is none.
2. Extract [the plugin's zip](https://github.com/PurrNet/Cheetah/releases/latest/download/purr-unreal-plugin.zip) into
   it, so that you have `Plugins/Purr/Purr.uplugin`.
3. Open the project, and answer **Yes** where Unreal asks to rebuild the missing modules.

To pin a release, take the plugin of its tag (such as `v0.36.0`) instead:

```
git clone --depth 1 --branch v0.36.0 https://github.com/PurrNet/Cheetah-Unreal.git Plugins/Purr
```

The editor fetches its `purr` as it opens and shows how far it is in the status bar. Play waits until it is there.

## Another purr

A `purr` you built yourself, or a cache of your own on a build server, is named here. It must be the version of the
package, or a development build of it: another one is refused, with both versions.

On a build server, or for one run, name it in the `PURR_COMMAND` environment variable. That comes before the project's own
setting. `PURR_TOOLCHAINS` names the folder downloads are kept in.

The setting is **Editor Preferences > Plugins > PurrNet Cheetah > Purr Path**.

## What purr writes

Play lowers your game's C++ and Blueprints and builds them in the project's `Intermediate` folder, which Unreal keeps
out of a package and you keep out of git. Nothing there is yours to edit, and deleting it only makes the next Play build
everything again.

## Upgrading

Close the editor, delete `Plugins/Purr`, and extract the new version in its place. Extracted over the old one, files the
new version no longer has stay behind, and Unreal compiles them too. Open the project and let Unreal rebuild the
modules: the editor fetches the new version's `purr`. (If you set Purr Path or `PURR_COMMAND`, update it to the matching
version or clear it so the plugin uses its own.)

Where you installed the plugin from **Tools > PurrNet > PurrNet Packages**, press **Update** there instead, and restart
Unreal when it asks.

## From 0.59 and older

**Animations look smoother, and show up to a tick later**: a character's bones now move between ticks, in step with its body.

## From 0.58 and older

Players now hear each other's inputs a little before the tick they're for. A changed client could see an input early and
answer it. Turn **Early Inputs** off in [the game's settings](settings.md) where that would be unfair, such as in a game
decided by what two players do in the same tick.

**An object under one that isn't simulated** now has its local place on that one, as in your engine, not the world's: take out what your code did to make up for it.

**Two Physical Materials** now mix as their **Combine Modes** say, as in Unreal. That's the average of the two unless you set
it, so bodies slide a little differently, and a ball bounces less off a floor of the default material. Set the ball's
Restitution Combine Mode to **Max** for the bounce it had. A match saved or recorded before the update goes on by the old rule.

**Kill Z** (World Settings) now works: an Actor that physics or its character movement takes below it is destroyed, as in
Unreal, where it fell on before. A level that doesn't set it has Unreal's own, 10 km down. Untick **Enable World Bounds
Checks** to let things fall on.

**Generate Overlap Events** now counts, as in Unreal: a trigger hears a component only where both have it on. A Skeletal Mesh
has it off by default, so hit bones that came into a trigger before no longer do until you turn it on. The build warns of a
trigger and of hit bones that nothing is told of.

**Which notifies the match hears** is now what the animation says, as in Unreal:

- Of a blend space, those of the animation that shows most. Set its **Notify Trigger Mode** to **All Animations** to hear
  the others.
- Of an evaluator, none while its **Teleport to Explicit Time** is on, as it is by default. Turn it off to hear those on the way.
- A notify's **Trigger Weight Threshold** and **Trigger on Follower** count.

**A transition from a state to itself** is taken where its **Allow Inertialization for Self Transitions** is on. And root motion
that turns an Actor turns it all the way while its animation blends in, as in Unreal.

**A Landscape with a Collision Mip Level above 0** has its ground exactly where Unreal has it. And hit bones keep their size
where **Skip Scale from Animation** is on, or where the mesh is scaled differently along its axes.

**A constraint's Angular Rotation Offset and Scale Linear Limits** now count, as in Unreal. So do a collision shape's own
**Collision Enabled** and **Contribute to Mass**. A linear limit with **Soft Constraint** on and no stiffness or damping holds
nothing. Untick Soft Constraint to keep the limit.

**The build now warns of every setting you changed that does nothing in the match**, such as a component's **Inertia Tensor
Scale**. Nothing plays differently.

**A body your code moves** and then lets go with `SetSimulatePhysics(true)` now flies on at the speed it was moved at, as in
Unreal, where it stopped before. To let it go at rest, call `SetPhysicsLinearVelocity(FVector::ZeroVector)` there too.

**A body spins as fast as the project's Max Angular Velocity lets it** (Project Settings > Physics, 3600 degrees a second in a new
project), as in Unreal, where each could turn 45 degrees a tick before, 2700 a second at 60 ticks. To hold one to less, tick
**Max Angular Velocity** on its Purr Body and give it a number.

**`ON(Touched)`, `ON(Parted)` and `ON(Hit)`** now come once for each other Actor, however many components of the two touch,
where they came for each pair of components before.

**Linear and Angular Damping** now slow a body as much as in Unreal, where they slowed it less before. With a Linear Damping
of 6, a body that's thrown goes 10% less far and one that falls ends 10% slower. If you raised them to make up for that,
lower them again. With Unreal's default damping there's next to no difference.

A program of your own in C that runs matches with `purr/session.h` sends packets where it sent local data. Each packet has a
type, a number you choose:

| Before | Now |
|---|---|
| `purr_session_listen_data(s, receive, user)` | `purr_session_hear_packets(s, &type, 1, receive, user)`. `receive` is given the packet's type in place of the sender's connection |
| `purr_session_send_data(s, data, size)` | `purr_session_send_packet(s, type, NULL, 0, data, size)`, which returns `PURR_PACKET_SENT` or why it wasn't sent |
| `purr_session_data_generation(s)` | `purr_session_generation(s)` |

## From 0.55 and older

A match no longer starts by itself as a level loads: it starts when
[something starts it](network.md#what-starts-a-match), the start flags or your code. With no flag set and no call to
`Session`, pressing Play starts no match and spawns no player.

- **A level** used to play alone. The start flags in **Project Settings > Plugins > PurrNet Cheetah > Testing** start a match
  now, on by default: Play and a Standalone Game meet in this computer's test room.
- **A game whose menu decides** clears the flags and calls `Start` of **Purr Match**, **Open Match** or **Join Match**. In no
  match, **Open Match** starts one.
- **A menu's Play button** that only opens a level now starts a match first
  ([A menu before the match](scenes.md#a-menu-before-the-match)).
- **Hosting Mode** has two more choices, **Dedicated Server** and **Single Player**.
