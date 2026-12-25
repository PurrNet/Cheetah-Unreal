<!-- Written by the framework's docs tool from its shared page shared-libraries.md: edit that page and write it again, not this file. -->

# Sharing simulation libraries

A single simulation library can supply the same rules to several games or engines. Add the library once
and use its types and functions in simulated code. The game compiles the library with your code. No
binding scripts are needed. You can keep writing the whole game in your usual language.

## Add a library

Put loose `.purr` files beside your C++, anywhere in a module's folder under `Source`. List separate packages in
`purr.packages`, beside the `.uproject`.

For example, keep a `combat` folder beside the game projects. Its own `purr.packages` starts with
`package Combat`. In the game's manifest, add the path to the folder on a line by itself.
Paths start at the folder containing the manifest.

Use `../combat` from the project root.

Include only packages you trust. Packages can include native code. A library can list dependencies of
its own. You only need to list the library your game uses directly.

## Use the shared rules

Suppose `Combat` provides a `Stats` value with `health` and `armor` fields, a `CreateStats` function and
a `CalculateDamage` function. A simulated method can create a fighter's stats and apply a hit like this.

```cpp
// At the top of the file
#include "Combat.purr.h"

// In a simulated method
FCombatStats Stats = Combat::CreateStats(100);
Stats.health -= Combat::CalculateDamage(10, Stats.armor);
```

In Blueprint the library's structs and enums are types like any other, and each function is a node under the library's name. Its
fields and functions keep the names the library gives them.

Call these helpers from simulation code. Views can read the results. For a library that travels between
engines, use named namespaces, structs with plain fields, enums and free functions taking values.
Fields and parameters can be numbers, booleans, text, vectors, quaternions, players, your own structs and enums, and
lists and maps of those. A parameter can have a default, which a call may leave out. A namespace can be in another,
as `Combat.Rules`. Give functions unique names even after casing changes. Keep the library independent of the host
game so its declarations can be generated before the game compiles.

If a library has something your language can't use, the error names it and says what to change.

## Get completions and errors

The plugin writes a header for each namespace, `Combat.purr.h`, as you save the library or open the editor, and again before Unreal's own
build. Commit these headers with the project. New types reach your C++ by Live Coding or a build, as from any new header. On a
machine with no editor, run `purr unreal --shared <project folder>` before building.

Save the library to refresh the names your editor offers. Renaming a function leaves the old call in
place so you can see which lines need updating. Allow time for compilation and indexing. If a completion
list is already open, typing another character can refresh it. If the library has an error, fix that
first. Your editor may still show the last valid declarations until the library compiles again.
