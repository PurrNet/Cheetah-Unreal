<!-- Written by the framework's docs tool from its shared page workers.md: edit that page and write it again, not this file. -->

# Long work on another thread

> **Not in Unreal yet.** Unreal compiles ordinary C++ and runs Async(EAsyncExecution::ThreadPool, ...) with moved inputs.

Building a chunk's mesh or a large level can take longer than a frame. Put that work in a task on Unreal's thread pool and it runs on
another thread. Calling it starts it, and `await` gives you what it made. You can use it in a menu, an editor tool,
or a view. You don’t need a running match.

**Build the game first.** A worker needs its compiled code, even in the editor. If the code is missing or the
arguments have changed, rebuild the Cheetah game. The call won’t run the original method on the caller’s thread.

The worker gets a copy of the inputs when you call it. You can immediately reuse your array. To keep the worker’s
changes, return the array and use the result of `await`. A call started before a match can finish after the match
starts. On the web, enable cross-origin isolation so the browser can start WebAssembly threads.

## What to know

- **The worker gets copies.** Changing a list after you pass it doesn't affect the worker. Large lists take time to
  copy, so pass only what it needs.
- **A worker is written like simulated code.** It can't use Unreal's objects or plain C++ (an Animation Blueprint, an audio component, a widget, a plain Actor), the match, the clock, random numbers
  or fields that change. Read what you need first and pass it in. Math, vectors and logging are fine. The error names
  the line.
- **A worker returns what it made**, and only that comes back.
- **What a worker and the match both need** goes in a plain helper both call. A worker itself is only awaited.
- **If the game is built again while a worker runs**, the new build starts it again with the same values, and the
  `await` goes on with its result.

## Where you can await one

- A `Tick`.
- A method marked `ON(Event, Local)`, once for each event this machine hears.
- Your own code outside the match: a button, a menu, a tool.

Simulated code can't start one, because each machine would finish at a different time. For a level that must be the
same for everyone, build it in simulated code from the match's seed ([Procedural geometry](geometry.md)).

## Priority and stopping

Urgent work starts before normal work, and background work last. What awaits a cancelled task never goes on.
