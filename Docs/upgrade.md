<!-- Written by the framework's docs tool from its shared page upgrade.md: edit that page and write it again, not this file. -->

# Installing and upgrading

The package and the `purr` command go together: `purr` builds your game, and each version of the package fits one
version of it. A released package downloads its own `purr` the first time it's needed, and the build waits for it.
Each version is kept in its own folder under your local application data (`PurrNet/Cheetah/purr/`), so projects on
different versions don't get in each other's way, and a Unity, a Godot and a web project of one version share it.

## Installing

You need Unreal Engine 5.8 or 5.9 and its C++ build tools (on Windows, **Game development with C++** in the Visual Studio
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
