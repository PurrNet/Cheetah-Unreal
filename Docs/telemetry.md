<!-- Written by the framework's docs tool from its shared page telemetry.md: edit that page and write it again, not this file. -->

# Telemetry

Cheetah sends us anonymous usage data, so we know which engine versions to support and what to work on.

## What is sent

| When | What |
|---|---|
| You open the project in the editor | Cheetah's version, the engine's version and your operating system |
| You open a room, or are in a match with others | Cheetah's version, the engine's, how it's connected (such as `Consensus` or `Direct`) and how many players are in it |

Each also says whether it came from the editor or a packaged game, and has two random-looking IDs:

- **Installation**: a random ID made on each machine.
- **Project**: a hash of your project's **Project ID**. It can't be turned back into a name.

We never send names, room codes, file names, code or anything a player types. Our server doesn't store IP addresses with it.

Builds of your game send the second row too, from your players' machines. Mention it in your game's privacy policy, or turn it off.

## Turn it off

Untick **Project Settings > Plugins > PurrNet Cheetah > Privacy > Send Telemetry**, then package your game again. The setting is saved in
the project, so it's off for everyone who works on it.

## Never sent

- By a game or editor with no window, which includes dedicated servers
- Where the `CI` environment variable is `true`
- In web builds

- For a match you play alone, unless you open a room for it
