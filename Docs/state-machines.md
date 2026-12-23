<!-- Written by the framework's docs tool from its shared page state-machines.md: edit that page and write it again, not this file. -->

# State machines

A state machine runs different code depending on what an object is doing: a guard patrols, chases, attacks. The state
is an ordinary field of an enum type: set it to change state, and read it anywhere, in a view too. A table, declared
once as a static field of the class, names each state's methods: what runs as the state is entered, every tick while
it is in it, and as it is left. The state and which state was entered last are part of the match: rolled back and
replayed with it, and checked every tick.

```cpp
UENUM(BlueprintType)
enum class EGuardMode : uint8 { Patrol, Chase, Attack };

UCLASS()
class AGuard : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() EGuardMode Mode = EGuardMode::Patrol;
	UPROPERTY() bool bSeesPlayer = false;
	UPROPERTY() float Speed = 0;
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> Alarm;

	SIMULATE() void Think() { Machine.Run(this); }

	void Patrol()
	{
		if (bSeesPlayer) Mode = EGuardMode::Chase;
	}

	void StartChase() { Speed = 600; }

	void Chase()
	{
		AddActorWorldOffset(GetActorForwardVector() * Speed * Match::DeltaTime());
		if (Machine.TicksIn(this) >= 60) Mode = EGuardMode::Attack;
	}

	void StopChase() { Speed = 0; }

	void Attack()
	{
		if (!bSeesPlayer) Mode = EGuardMode::Patrol;
	}

	ON_CHANGED(Mode, Local) UFUNCTION() void ShowMode(EGuardMode Was, EGuardMode Now)
	{
		if (Now == EGuardMode::Chase) UGameplayStatics::PlaySoundAtLocation(this, Alarm, GetActorLocation());
	}

	// Each state, and its methods: Enter, Simulate, Exit. nullptr for none
	static inline const TStateMachine<AGuard, EGuardMode> Machine = TStateMachine(&AGuard::Mode)
		.State(EGuardMode::Patrol, nullptr, &AGuard::Patrol)
		.State(EGuardMode::Chase, &AGuard::StartChase, &AGuard::Chase, &AGuard::StopChase)
		.State(EGuardMode::Attack, nullptr, &AGuard::Attack);
};
```

## When a state changes

A state set is entered at the machine's next run, not at once: there the old state's exit runs, then the new state's
enter, then its tick, all in that run. A state set inside an enter or a tick is entered at the run after, so one tick
never goes round in a loop. The first run enters the state the field holds. Setting the state the object is already
in does nothing; to enter it again (run its exit and enter once more), restart it:

```cpp
Machine.Restart(this);
```

The machine also says how many ticks the object has been in its state: 0 in the tick it was entered.

| Call | What it does |
|---|---|
| `TStateMachine(&AGuard::Mode)` | The machine of the class's enum field that holds the state |
| `.State(Value, Enter, Simulate, Exit)` | A state's methods, methods of the class with no parameters; the last ones may be left out, and `nullptr` is none |
| `Machine.Run(this)` | Enters a state set since the last run, then runs the state's `Simulate` |
| `Machine.Restart(this)` | Enters the state again at the next run, though it hasn't changed |
| `Machine.TicksIn(this)` | Ticks since the state was entered |

Declare the machine as a `static inline const` of the class, below the methods it names. A class may have several machines, each
over its own field. To change another Actor's state, set its field.

In a Blueprint it is the **State Machine** node, under Cheetah > Match: wire a variable of a C++ enum to **State**, and each state has a
pin that runs while the Actor is in it, with **Enter** and **Exit** pins ticked in Details. **Restart State Machine** and **Ticks In
State** are nodes beside it.

## Showing the state

The state is a field, so what only this machine shows reads it as any other ([views](views.md)). To play something
as the state changes, hear the field change on this machine, as the guard's alarm does: the handler is told the state
it was in and the one it's in now, once for each change, though the tick is replayed. Make it verified to hear only
the changes the server has confirmed ([reacting when a field changes](views.md#reacting-when-a-field-changes)).
Running and restarting the machine, and the ticks in a state, are the match's: a view that wants the ticks reads a
field the simulation copies them to.
