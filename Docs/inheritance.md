<!-- Written by the framework's docs tool from its shared page inheritance.md: edit that page and write it again, not this file. -->

# Simulated classes under other classes

A class that derives from `ASimulatedActor` can derive from another simulated class, abstract ones included. Override its methods, call the
base's body, find every object of the base and test which class one is, as you would anywhere else.

Here the base, `Pickup`, is abstract. It has a method each class under it gives a body, and a tick method a class may
override. A coin gives its own points; a jump boost gives one point, and overrides the tick: it calls the base's body
first, then bobs.

```cpp
UCLASS(Abstract)
class APickup : public ASimulatedActor
{
	GENERATED_BODY()
public:
	virtual int32 Points() const PURE_VIRTUAL(APickup::Points, return 0;);

	SIMULATE() virtual void Spin()
	{
		AddActorWorldRotation(FRotator(0, 90 * Match::DeltaTime(), 0));
	}
};
```

The coin, in a file of its own:

```cpp
UCLASS()
class ACoin : public APickup
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) int32 BonusPoints = 5;

	virtual int32 Points() const override { return BonusPoints; }
};
```

The jump boost, in a file of its own:

```cpp
UCLASS()
class AJumpBoost : public APickup
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) float Duration = 5;

	virtual int32 Points() const override { return 1; }

	virtual void Spin() override                     // the match's, as APickup's is
	{
		Super::Spin();                               // APickup's turn, then a bob of its own
		AddActorWorldOffset(FVector(0, 0, FMath::Sin(Match::Time() * 3)));
	}
};
```

A collector finds every pickup near it, whichever class it is:

```cpp
UCLASS()
class ACollector : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Score = 0;
	UPROPERTY() float Boosted = 0;

	SIMULATE() void Collect()
	{
		for (APickup* Pickup : Match::FindAll<APickup>())    // every ACoin and every AJumpBoost
		{
			if (FVector::Dist(Pickup->GetActorLocation(), GetActorLocation()) > 100) continue;
			Score += Pickup->Points();                       // the coin's or the jump boost's
			if (const AJumpBoost* Boost = Cast<AJumpBoost>(Pickup)) Boosted = Boost->Duration;
			Pickup->Destroy();
		}
	}
};
```

## How it works in the match

- **Each class holds the fields it declares.** A `Coin` holds its own fields and `Pickup`'s, and is found as both.
- **Finding the base finds every class under it**: a search for `Pickup`, in simulated code and in this machine's code,
  gives every `Coin` and every `JumpBoost`. Test which one it is as your language does, and read the class's own
  fields after the test.
- **An override runs for the objects of its class**, both where the base's own code calls the method and where it is
  called through a reference of the base's type. Which body runs is known when the game is built, so a call costs what
  a plain call does; only a call through a reference tests the object's class.
- **An override calls the base's body** where it wants it, before its own lines, after them, or not at all.
- **This machine's code is inherited too**: the base's views and local handlers run for the classes under it, an
  override in its place.

An override of a `SIMULATE` or `ON` method takes no mark of its own: it is the match's as its base's is, in the same order. A
`UPROPERTY() TObjectPtr<APickup>` takes an Actor of any class under it. What a Blueprint may override is a
`BlueprintNativeEvent`, as anywhere in Unreal: its graph runs in the match for that Blueprint's Actors, and its **Parent** node is
C++'s body.

## Refused

- **`Super::Method()` where no simulated class above has it** (PUE0007): take the line off.
- **A virtual `COMMAND`**: a command is one for every class. Have it call a virtual method each class overrides.
- **An override marked as another kind** (an `ON` of a `SIMULATE` method): leave its mark out.
