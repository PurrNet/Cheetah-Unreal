<!-- Written by the framework's docs tool from its shared page state-machines.md: edit that page and write it again, not this file. -->

# State machines

A state machine runs different code depending on what an object is doing: a zombie wanders, then chases. It needs
nothing special here. Write it as you would in a single-player game: the state is an ordinary field, so it is rolled
back and replayed with the match, and a sound or an effect goes in a method that [shows something](views.md).

## An enum

```cpp
UENUM(BlueprintType)
enum class EZombieMood : uint8 { Wander, Chase };

UCLASS()
class AZombie : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() EZombieMood Mood = EZombieMood::Wander;
	UPROPERTY() bool bSeesPlayer = false;
	UPROPERTY() float Speed = 0;
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> Growl;

	SIMULATE() void Think()
	{
		switch (Mood)
		{
		case EZombieMood::Wander:
			if (bSeesPlayer) ChangeMood(EZombieMood::Chase);
			break;
		case EZombieMood::Chase:
			AddActorWorldOffset(GetActorForwardVector() * Speed * Match::DeltaTime());
			if (!bSeesPlayer) ChangeMood(EZombieMood::Wander);
			break;
		}
	}

	void ChangeMood(EZombieMood Next)
	{
		if (Mood == EZombieMood::Chase) Speed = 0;    // leaving
		Mood = Next;
		if (Mood == EZombieMood::Chase)               // entering
		{
			Speed = 600;
			PlayGrowl();
		}
	}

	VIEW_CALL() UFUNCTION() void PlayGrowl() { UGameplayStatics::PlaySoundAtLocation(this, Growl, GetActorLocation()); }
};
```

## In a Blueprint

Use the **State Machine** node, under Cheetah > Match. Wire a variable of an enum to **State**: each state has a pin
that runs while the Actor is in it, with **Enter** and **Exit** pins ticked in Details. A state set is entered at the
node's next run. **Restart State Machine** enters the state again though it hasn't changed, and **Ticks In State** is
how many ticks the Actor has been in it, 0 in the tick it was entered.

## Showing the state

The state is a field, so what only this machine shows reads it as any other ([views](views.md)). To play something
as the state changes, hear the field change on this machine: the handler is told the state it was in and the one it's
in now, once for each change, though the tick is replayed
([reacting when a field changes](views.md#reacting-when-a-field-changes)).
