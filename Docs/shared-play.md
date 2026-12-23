<!-- Written by the framework's docs tool from its shared page shared-play.md: edit that page and write it again, not this file. -->

# Trying simulation edits together

> **Partly built in Unreal** (Hot reload with world state migration): Saved C++ and compiled graphs go into the match that plays; other machines in the match do not take the build in.

**Shared Play** lets one host change simulated code while everyone plays the same match. Save a method body on the
host, and the edit goes into the match on every machine. Undo and save to go back.

## Play together

Host and join as usual, from the same project. There is nothing to set up. When the host first saves a change, each
other machine asks whether to run the host's edits:

- **This match** takes every edit until the match ends.
- **Always in this project** never asks again on this machine.
- **No** keeps the code you have. The host's edit waits until you leave, and the host is told so.

**Say yes only to someone you trust: their code is compiled and run on your machine.** Edits are as protected as your
match's connection.

The edit goes in once every machine has built it. A built game can't take edits, so one in the match holds them back
too. Only the host's changes are shared: your own go in after you leave. Your project's files are never changed.

## What to change

Change the code inside methods: a speed calculation, a command's effect. Code that only shows things stays each
machine's own. A new field, file, scene, package or asset is refused, and the host is told why: share it through
version control and start again. Shared Play isn't in exported games.
