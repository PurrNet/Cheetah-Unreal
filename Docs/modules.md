<!-- Written by the framework's docs tool from its shared page modules.md: edit that page and write it again, not this file. -->

# Logic that several scripts share

Write a piece of logic once, with the values it keeps, and use it in any script: a cooldown, a combo counter, a burn
that ticks down. It needs nothing special. It's a small type with fields and methods, held in a field of each script
that uses it.

Here it's a struct.

```cpp
#pragma once
#include "CoreMinimal.h"
#include "Simulated.h"
#include "Cooldown.generated.h"

USTRUCT(BlueprintType)
struct FCooldown
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) float Length = 1;
	UPROPERTY() float Left = 0;

	void Step()
	{
		if (Left > 0) Left -= Match::DeltaTime();
	}

	bool Use()
	{
		if (Left > 0) return false;
		Left = Length;
		return true;
	}
};
```

A turret reloads with one:

```cpp
#pragma once
#include "CoreMinimal.h"
#include "Cooldown.h"
#include "Simulated.h"
#include "Turret.generated.h"

UCLASS()
class ATurret : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) FCooldown Reload;
	UPROPERTY() int32 Shots = 0;

	SIMULATE() void Fire()
	{
		Reload.Step();
		if (Reload.Use()) Shots++;
	}
};
```

A beacon has two:

```cpp
#pragma once
#include "CoreMinimal.h"
#include "Cooldown.h"
#include "Simulated.h"
#include "Beacon.generated.h"

UCLASS()
class ABeacon : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) FCooldown Blink;
	UPROPERTY(EditAnywhere) FCooldown Alarm;
	UPROPERTY() bool bLit = false;
	UPROPERTY() int32 Alarms = 0;

	SIMULATE() void Pulse()
	{
		Blink.Step();
		Alarm.Step();
		if (Blink.Use()) bLit = !bLit;
		if (Alarm.Use()) Alarms++;
	}
};
```

- **Its fields are the match's**, as the script's own are: predicted, rolled back and the same on every machine.
- **Nothing in it runs by itself.** Your `SIMULATE()` method calls it, so the order is the one you read there. A cooldown whose
  step you never call never ends.
- **Each field is one of its own.** `blink` and `alarm` count apart, and so do two beacons.

`EditAnywhere` on both the struct's field and the Actor's lets the Details panel set each Actor's `Reload.Length`.

## One that uses others, and its object

One can hold another, and one can be handed the object it's on. Take the object as the base type, and any script can
use it. This one makes whatever has it hop:

```cpp
#pragma once
#include "CoreMinimal.h"
#include "Cooldown.h"
#include "Simulated.h"
#include "Hop.generated.h"

USTRUCT(BlueprintType)
struct FHop
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere) FCooldown Rest;
	UPROPERTY(EditAnywhere) float Height = 50;
	UPROPERTY() int32 Hops = 0;

	void Step(ASimulatedActor* Owner)
	{
		Rest.Step();
		if (!Rest.Use()) return;
		Hops++;
		Owner->SetActorLocation(Owner->GetActorLocation() + FVector(0, 0, Height));
	}
};
```

A frog has one, and hands itself over:

```cpp
#pragma once
#include "CoreMinimal.h"
#include "Hop.h"
#include "Simulated.h"
#include "Frog.generated.h"

UCLASS()
class AFrog : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) FHop Hop;

	SIMULATE() void Move() { Hop.Step(this); }
};
```

It can keep the object too, in a field of the same base type, and test which class it is.

`if (AFrog* Frog = Cast<AFrog>(Owner))` gives the Actor, to read and change.

**Moving the object through the parameter has a cost.** The game can't tell which object that is, so the method runs on
one thread. That's fine for a few objects. For thousands, give back how far to move, and let the script move itself.

## Many of them

Several go in an array, as any value does:

```cpp
#pragma once
#include "CoreMinimal.h"
#include "Cooldown.h"
#include "Simulated.h"
#include "Caster.generated.h"

UCLASS()
class ACaster : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TArray<FCooldown> Spells;
	UPROPERTY() int32 Casts = 0;

	SIMULATE() void Step()
	{
		for (FCooldown& Spell : Spells)
		{
			Spell.Step();
			if (Spell.Use()) Casts++;
		}
	}
};
```

## Which way to share

| What you share | Write |
|---|---|
| Values and the code that changes them, in scripts with nothing else in common | A type like the ones on this page |
| A calculation that keeps nothing | A static function, called from anywhere |
| Fields and methods every script of a kind has | [A base class](inheritance.md) |
| Behavior that runs by itself on objects of many kinds | A script of its own on the object ([Code over many objects](scripts.md#code-over-many-objects)) |

A Blueprint shares calculations with a Function Library or a macro. A Blueprint struct has no functions, so what keeps
values between ticks is a `USimulatedComponent`, or a C++ struct the Actor steps in C++.

## Refused

- **`TFunction`, `TFunctionRef` and templates of your own** (PUE0004): write the struct for the type it holds, and give
  back what happened, as `Use()` does.
