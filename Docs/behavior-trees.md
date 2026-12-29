<!-- Written by the framework's docs tool from its shared page behavior-trees.md: edit that page and write it again, not this file. -->

# Behavior trees

A behavior tree decides what an AI does each tick: try this, else that, in this order. You declare the tree once, as a
static field of the class, and run it for each entity in a tick. The steps (the tree's leaves) are your own methods,
with the entity's fields at hand. Each entity's place in the tree (the step still running, its waits and cooldowns) is
part of the match: rolled back and replayed with it, and checked every tick.

```cpp
UCLASS()
class AGuard : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() float StunTimer = 0;
	UPROPERTY() bool bSeesPlayer = false;
	UPROPERTY() int32 AlertLevel = 0;

	SIMULATE() void Think() { Brain.Run(this); }

	EBehaviorStatus HandleStunned()
	{
		if (StunTimer <= 0) return EBehaviorStatus::Failure;
		StunTimer -= Match::DeltaTime();
		return EBehaviorStatus::Success;
	}

	EBehaviorStatus See() { return bSeesPlayer ? EBehaviorStatus::Success : EBehaviorStatus::Failure; }

	EBehaviorStatus Chase()
	{
		AlertLevel++;
		return EBehaviorStatus::Success;
	}

	EBehaviorStatus Patrol()
	{
		// walk along the waypoints...
		return EBehaviorStatus::Success;
	}

	static inline const TBehaviorTree<AGuard> Brain = TBehaviorTree<AGuard>::Selector(
		&AGuard::HandleStunned,
		TBehaviorTree<AGuard>::Sequence(&AGuard::See, &AGuard::Chase),
		TBehaviorTree<AGuard>::Cooldown(10, &AGuard::Patrol));
};
```

A step returns one of three answers: **success**, **failure**, or **running** (not done yet: ask me again next tick).
A step can read and write the entity's fields, find other entities and cast rays, as any simulated code does. A class
under the guard's can override a step, or a method a step calls: the same tree then runs the override for its entities.

## The nodes

| Node | What it does |
|---|---|
| `Selector(Children...)` | Tries the children in order until one succeeds or is running |
| `Sequence(Children...)` | Runs the children in order until one fails or is running |
| `Inverter(Child)` | Turns the child's success into failure and failure into success |
| `Succeeder(Child)` | Succeeds whatever the child answered (running stays running) |
| `Repeat(Count, Child)` | Runs the child `Count` times, once a tick at most (`0`: for ever), and fails at its first failure |
| `Cooldown(Ticks, Child)` | Runs the child; once it has finished, fails without running it for `Ticks` ticks |
| `Wait(Ticks)` | Is running for `Ticks` ticks, then succeeds |
| `&AGuard::Method` | A step: a method of the class with no parameters that returns `EBehaviorStatus` |

They are static methods of `TBehaviorTree<AGuard>`. Declare the tree as a `static inline const` of the class, below the methods it
names. `Repeat`, `Cooldown` and `Wait` take whole numbers written as constants. Unreal's own Behavior Tree asset runs on this machine
alone, and isn't the match's.

## Important: `Selector` is stateful (`Running` vs `Success`)

When a step answers running, its selector and sequence **go straight back to that step on the next tick**, without
asking the steps before it again. That is what a wind-up or an attack that lasts several ticks needs.

A priority list is different: being stunned must interrupt a chase, and a chase a patrol, on any tick. There, return
success from the steps that run every tick (moving one tick along the patrol is a success), so the tree starts from
the top on the next tick. To cancel a running step at once, when the guard is stunned for example, reset the entity's
place in the tree:

```cpp
Brain.Reset(this);
```

Given another guard, it starts that one over.
