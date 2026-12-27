<!-- Written by the framework's docs tool from its shared page link-project.md: edit that page and write it again, not this file. -->

# Link your PurrNet project

A PurrNet project is your game on [purrnet.dev](https://purrnet.dev). It's free. Its rooms, players and matches show on
its dashboard.

**While you play from the editor, you don't need one.** A packaged game does: without a project it can't open or join
rooms that no player hosts.

## Link it

1. On [purrnet.dev](https://purrnet.dev), open your project, or make a free one. Copy its **public key** from its **API
   keys** page. It starts with `pk_pub_`.
2. Paste it in **Project Settings > Plugins > PurrNet Cheetah > Project Key**.
3. Extract [the PurrNet plugin's zip](https://github.com/PurrNet/Cheetah/releases/latest/download/purrnet-unreal-plugin.zip)
   into `Plugins`, beside `Plugins/Purr`, and open the editor again.
4. Sign in under **Tools > PurrNet > PurrNet Packages**, as a member of the project.
5. Package your game again: one you packaged before has no project. Packaging registers each build with your project.

The public key is safe in your game. Never put a secret key (`sk_`) there.

## On a build machine

Nobody is signed in there. Set `PURR_CONSENSUS_PUBLISHER_TOKEN` to the token on your project's **Relay** page, and keep
it out of the game and the repository.
