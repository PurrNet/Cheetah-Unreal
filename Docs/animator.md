<!-- Written by the framework's docs tool from its shared page animator.md: edit that page and write it again, not this file. -->

# Animation the match depends on

Most animation is only looks: play it from this machine's code with the engine's own animation, and nothing changes
(see [What only this machine shows](views.md)).

Use a Purr Animator when the match depends on the animation: a sword that hits at a certain frame, a hand bone that
holds a hitbox, a step that moves the character. It runs the state machine inside the match. It is rolled
back and replayed with the match, it follows the match's time scale, and the bones on screen follow the match's pose.

## Setting it up

1. Give the Actor a **Skeletal Mesh** component with your **Animation Blueprint** as its **Anim Class**, as you would without
   Cheetah.
2. Add a **Purr Animator** component beside it, in the Blueprint's **Components** panel or with `CreateDefaultSubobject`.

The match now plays the Animation Blueprint's **AnimGraph**: its state machines, blend spaces, layers and transitions, as they're
drawn. Its **Event Graph** doesn't run. Set the variables your graph reads from simulated code instead.

A transition's rule compares the Animation Blueprint's own variables, or how far its state has played. A node or a rule the match
can't play is an error on that node, which says what to draw in its place.

## Driving it from simulated code

Set its parameters and read its state in the match, as you would with the engine's own animator:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "PurrAnimator.h"
#include "Simulated.h"
#include "Automaton.generated.h"

USTRUCT() struct FSwingHit : public FMatchEvent { GENERATED_BODY() };

UCLASS()
class AAutomaton : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrAnimatorComponent> Animator;
	UPROPERTY() float MoveSpeed = 0;
	UPROPERTY() bool bSwingQueued = false;
	UPROPERTY() bool bIdle = false;
	UPROPERTY() int32 SwingHits = 0;

	AAutomaton() { Animator = CreateDefaultSubobject<UPurrAnimatorComponent>(TEXT("Animator")); }

	COMMAND(WithSender) void Swing(FPlayerID Sender) { bSwingQueued = true; }

	SIMULATE() void Drive()
	{
		Animator->SetFloat(TEXT("Speed"), MoveSpeed);    // the Animation Blueprint's own variables, by name
		if (bSwingQueued)
		{
			Animator->SetTrigger(TEXT("Swing"));     // a bool of its that one transition takes
			bSwingQueued = false;
		}
		bIdle = Animator->GetCurrentAnimatorStateInfo().IsName(TEXT("Idle"));
	}

	// An Anim Notify on the Swing animation named SwingHit
	ON(SwingHit) void OnSwingHit(const FSwingHit& Hit) { SwingHits++; }
};
```

Its functions are `SetFloat`, `SetBool`, `SetInteger` (an enum too), `SetTrigger`, `ResetTrigger`,
`GetCurrentAnimatorStateInfo`, `GetNextAnimatorStateInfo`, `GetAnimatorTransitionInfo`, `IsInTransition`, `Play`, `CrossFade` and layer
weights. `GetSocketLocation(TEXT("hand_r"))` is where the match has a bone or a socket this tick, for a hit or for what a hand
throws. In a simulated graph they are the nodes under **Cheetah > Animator**.

A name the Animation Blueprint doesn't have is an error at your line, with the names it has (`PUE0018`).

Root motion moves the Actor in the match when the Animation Blueprint's **Root Motion Mode** is **Root Motion from
Everything**. Call `Animator->SetApplyRootMotion(...)` to change it as the game runs.

### Reading it from this machine's code

A HUD, a sound or a `Tick` reads the Purr Animator by the same functions: they answer as the last frame showed
the match's animator, where it is in a blend included. It changes nothing of the match there, so a change (`SetFloat`, `Play`)
is left undone and an error says so. Send a [command](commands.md) to ask the match for it.

## Clip events

A clip event runs a match event at a moment of an animation, on every machine, when the match's animation crosses it.
During forward playback the step includes its ending time. It includes its starting time only on entry.
On a looping clip, time zero and the clip's end are the same point. An event at either fires on entry at
zero and on each wrap. Put it at just one end to avoid sending it twice.

Playback carries rounding forward so a small error from adding one tick doesn't build up on each
loop. Events, poses and root motion use the same playback time. At 60 ticks per second, a marker
halfway through a one-second loop at normal speed fires on the 30th step, then every 60 steps.
Changing speed, blending or interrupting a state can change when a marker fires. For a beat that
must continue independently of the animation, schedule it by match tick.

Add a **New Notify** to an animation and name it as one of your events, without the `F`: `SwingHit` for `FSwingHit`. The `ON(SwingHit)`
methods on that Actor run when the match crosses it. A notify of a class with fields hands them to the event's fields of the same
names. A notify state can't be an event of the match: put a notify where it starts.

A class of notify with nothing to say to the match, such as **Play Sound**, runs on this machine, as Unreal has it.

## Where a bone is

`GetSocketLocation(TEXT("hand_r"))` on the animator is where this tick's pose has a bone or a socket, and
`GetSocketRotation` and `GetSocketTransform` say the rest.

## Bones and time

- **Bones**: the bones of the model are placed from the match's pose every frame, so what a player sees is what the
  match's hitboxes saw, rollbacks included.
- **What you read of a bone** in simulated code is this tick's pose, with what your code moved ([Where a bone is](#where-a-bone-is)).
- **Time**: the Purr Animator advances by the match's scaled tick length, so pausing the match (a time scale of `0`)
  freezes animations and clip events on every machine (see [The match clock](time-scale.md)).

- **Hit shapes**: the bodies of the mesh's **Physics Asset** follow the match's bones, so a trace meets the arm where it is, and
  `Hit.BoneName` says which bone it met.
- **Montages** played on the mesh from this machine's code show over the match's pose, in their **Slot**, and change nothing in
  the match.
