<!-- Written by the framework's docs tool from its shared page upgrade.md: edit that page and write it again, not this file. -->

# Installing and upgrading

> **Partly built in Unreal** (Automatic release purr fetch into shared cache): The plugin fetches its version of purr and checks an override. The editor test covers fetch faults but does not check Play waiting for the download.

> **Partly built in Unreal** (Editor / bundler live build & diagnostics): Play builds and runs the match, and the PurrNet Packages window installs the plugin; inspectors and file templates are not built.

The package and the `purr` command go together: `purr` builds your game, and each version of the package fits one
version of it. A released package downloads its own `purr` the first time it's needed, and the build waits for it.
Each version is kept in its own folder under your local application data (`PurrNet/Cheetah/purr/`), so projects on
different versions don't get in each other's way, and a Unity, a Godot and a web project of one version share it.

## Installing

You need Unreal Engine 5.8 and its C++ build tools (on Windows, **Game development with C++** in the Visual Studio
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

A `purr` you built yourself, or a cache of your own on a build server, is named here. It must match the package's
version.

**Editor Preferences > Plugins > PurrNet Cheetah > Purr Path**, or the `PURR` environment variable. `PURR_TOOLCHAINS`
names the folder the editor keeps its downloads in.

## What purr writes

Play lowers your game's C++ and Blueprints and builds them in the project's `Intermediate` folder, which Unreal keeps
out of a package and you keep out of git. Nothing there is yours to edit, and deleting it only makes the next Play build
everything again.

## Upgrading

Close the editor, delete `Plugins/Purr`, and extract the new version in its place. Extracted over the old one, files the
new version no longer has stay behind, and Unreal compiles them too. Open the project and let Unreal rebuild the
modules: the editor fetches the new version's `purr`. (If you set Purr Path or `PURR`, update it to the matching version
or clear it so the plugin uses its own.)

Where you installed the plugin from **Tools > PurrNet > PurrNet Packages**, press **Update** there instead, and restart
Unreal when it asks.
