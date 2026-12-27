<!-- Written by the framework's docs tool from its shared page ranked-matches.md: edit that page and write it again, not this file. -->

# Ranked matches your server checks

In a ranked match, your own server says who plays and finds out who won. It makes the match for the accounts your
matchmaker put together, and each player joins with a **pass** of their own. When the match is over, purrnet.dev runs it
again from what the relay recorded and tells your server the result. No player's machine is asked, so none can lie about
it.

Your server never talks to the game while it's played.

## What you need

- A game that plays in [Consensus rooms](consensus.md), with a PurrNet project linked.
- A [match result](match-result.md), and simulated code that finishes the match.
- A server of yours that knows who is signed in, with any login. The examples use Node.js. [Other languages](#from-another-language)
  can do the same.
- The project's **secret key** (`sk_...`), from the API keys page of your project on [purrnet.dev](https://purrnet.dev).
  Keep it on your server and never put it in the game.

```bash
npm install @purrnet/consensus
```

## 1. Make the match

```js
import { ConsensusServer } from "@purrnet/consensus";

const consensus = new ConsensusServer({ secretKey: process.env.PURRNET_SECRET_KEY });

// Your matchmaker put two accounts together
const { passes } = await consensus.create({ name: "ranked-8841", players: ["acc_1", "acc_2"] });
await send("acc_1", passes["acc_1"]);    // `send` is yours: over your own connection to that player
await send("acc_2", passes["acc_2"]);
```

- **`players`** are your own IDs, in order: the first is player 1 of the match. They stay on purrnet.dev. The relay and
  the other players never see them.
- **`name`** is yours for the match. Asking again with the same name and players gives the same passes, so a request that
  timed out is safe to repeat.
- **`region`** picks where the room opens, like `"france"`. Left out, it's the region nearest to whoever comes first.
- **`expiresIn`** is how many seconds the players have to start, an hour by default.

## 2. Join with the pass

A pass is used like a room code. Every player joins, and nobody opens the room: whoever comes first does it by joining.

```cpp
Match()->Join(Pass);
```

- **A pass is a seat.** Whoever joins with it is that player, so send each player only their own. Nobody gets in without
  one.
- **To come back** after a lost connection or a restarted game, join with the same pass.
- **A match is played once.** When its room has closed, its passes open nothing.
- **Everyone needs the same build**, and nobody can change the code while the match runs.

- **The match starts in the level of whoever comes first.** That is the word of a player's machine. If your game has
  several maps, choose one in simulated code, or store the map in the result and have your server compare it.

## 3. Find out who won

A few seconds after a match is over, purrnet.dev can tell your server about it. Your server asks for a **check**, and hears
again when that's done. Set the address once and keep the secret it answers with:

```js
const { secret } = await consensus.setWebhook("https://api.example.com/purrnet");
```

```js
import { readWebhook } from "@purrnet/consensus";

app.post("/purrnet", express.raw({ type: "*/*" }), async (request, response) => {
    let match;
    try {
        match = readWebhook(secret, request.headers, request.body);   // The bytes as they came, not parsed JSON
    } catch {
        return response.sendStatus(400);      // Someone else sent it
    }
    if (match?.check?.status === "finished") await grant(match.id, match.check.result);
    else if (match?.status === "ended" && !match.check) await consensus.askCheck(match);
    response.sendStatus(204);                 // Within 10 seconds, or it's sent again
});
```

`grant` is yours. Grant once for each match ID, as a message can come twice. What your server doesn't take is sent again for
three days.

`check.result` is your [match result](match-result.md) with the fields you gave it. A player in it is your own ID, like
`"acc_1"`.

| `check.status` | What it means |
|---|---|
| `waiting` | It hasn't been run yet |
| `finished` | The game finished the match. The result is final |
| `unfinished` | The room closed before that, and the result is how things stood. What it's worth is yours to decide |
| `changed` | The code was changed while it was played, so it can't be checked. Only in rooms anyone could join |
| `unknown-build` | purrnet.dev has no replay file of its build, as in Play Mode. A build of the game made with its project linked sends one |
| `failed` | It couldn't be run again. `check.reason` says why |

Only builds that people of your project published can be checked. To accept one release alone, compare `match.build`, or
name the `build` when you make the match.

A player who loses the connection or quits takes nothing away: the match goes on for the others, and is recorded to
its end. If the relay itself crashes, purrnet.dev has the match up to its last minute. It's `ended` some ten minutes later,
and its `ending` is `stopped`.

### Without a webhook

`check` asks and waits for the answer. `list` gives the matches that are over, from where you were:

```js
const { status, result } = await consensus.check("0f2c...");   // A match, or its ID
```

```js
let after = await load();                     // Where you were, null the first time
for (;;) {
    const { matches, next, more } = await consensus.list({ after });
    for (const match of matches) {
        if (!match.players) continue;         // A room anyone could join
        const { status, result } = await consensus.check(match);
        if (status === "finished") await grant(match.id, result);
    }
    await save(after = next);
    if (!more) await new Promise(done => setTimeout(done, 10_000));
}
```

`load` and `save` are yours. With a webhook, go through the list once when your server starts, for what it missed.

## From another language

It's all plain HTTPS, with your secret key in each request:

```bash
curl https://purrnet.dev/api/consensus/matches \
  -H "Authorization: Bearer $PURRNET_SECRET_KEY" -H "Content-Type: application/json" \
  -d '{ "name": "ranked-8841", "players": ["acc_1", "acc_2"] }'
```

The answer has the match's `id` and its `passes`. A `GET` of the same address lists the finished matches, 50 at a time.
Send the answer's `next` as `?after=` to go on from there.

Once a match is over, ask for its check, and read the match until its `check` isn't `waiting`:

```bash
curl -X POST https://purrnet.dev/api/consensus/matches/$ID/check -H "Authorization: Bearer $PURRNET_SECRET_KEY"
curl https://purrnet.dev/api/consensus/matches/$ID -H "Authorization: Bearer $PURRNET_SECRET_KEY"
```

`PUT { "url": "..." }` to `/api/consensus/webhook` sets the webhook. Its messages are signed as
[Standard Webhooks](https://www.standardwebhooks.com) says, which has libraries for most languages. Their `type` is
`match.ended`, `match.checked`, or `match.lost` for one that was played and of which nothing came. `data` is the match.

## Check on your own machines

You can also run matches again yourself, and need nobody's word for a result. Your server then needs the simulation of each
build you released. That is a **replay file** (`.prw`). Of the rest of your game it has only the names of the match's
singletons, components, inputs, commands and their fields, which a recording of a match shows them by. The game you
release has none of that. After each release, play one match with it and save its file:

```bash
npx purr-consensus add <the match's name, room or ID>
```

Keep the folder with your server's code, and give it as `replays`:

```js
const consensus = new ConsensusServer({ secretKey: process.env.PURRNET_SECRET_KEY, replays: "replays" });

const { status, result } = await consensus.checkHere(match);
```

The answer is the same as from `check`. A match of a build that isn't in the folder is `unknown-build`. In another language,
`npx purr-consensus check <match> --here` prints it as JSON.

A long match or a heavy game takes a while. Time one of yours before you size your servers.

## Good to know

- purrnet.dev runs a match for five minutes at most, and it can use 1 GiB of memory. A result can be 64 KiB of JSON.
- A match is checked once. Asking again gives the same answer, unless it `failed` or its build came later.
- The check proves that the result follows from what the players pressed. It can't tell a person from a program that
  plays for them. Every machine has the whole match, so a changed game can also show its player what they shouldn't see.
- A match is played on players' machines and has no host, so [your own check of who joins](who-joins.md) isn't asked.
  The passes take its place.
