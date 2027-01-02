<!-- Written by the framework's docs tool from its shared page views.md: edit that page and write it again, not this file. -->

# What only this machine shows

Your simulated code is the match: it runs the same on every machine, rolled back and checked. What a machine shows
(an animation, a sound, a UI panel, particles) is that machine's, and you write it apart from the match. A
class that derives from `ASimulatedActor` holds both: the match's fields and code, and beside them what this machine shows of it.

```cpp
USTRUCT()
struct FDamage : public FMatchEvent
{
	GENERATED_BODY()
	UPROPERTY() int32 Amount = 0;
};

UCLASS()
class AKnight : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Hp = 10;
	UPROPERTY(EditAnywhere) TObjectPtr<UAnimMontage> Flinch;
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> HitSound;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Mesh;
	UPROPERTY() TObjectPtr<UUserWidget> DeathScreen;                 // a widget of yours

	AKnight()
	{
		Mesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Mesh"));
		Mesh->SetupAttachment(RootComponent);
	}

	ON(Damage) void Hurt(const FDamage& Damage)                      // the match
	{
		Hp -= Damage.Amount;
		PlayHit();                                                   // this machine, once the tick has run there
		if (Hp <= 0) ShowDeath();                                    // ...once the server confirmed the tick
	}

	VIEW_CALL() UFUNCTION() void PlayHit() { Mesh->GetAnimInstance()->Montage_Play(Flinch); }
	VIEW_CALL(Verified) UFUNCTION() void ShowDeath() { DeathScreen->AddToViewport(); }

	ON(Damage, Local) UFUNCTION() void ShowHurt(const FDamage& Damage)   // this machine, when it hears the event
	{
		UGameplayStatics::PlaySoundAtLocation(this, HitSound, GetActorLocation());
	}

	virtual void Tick(float DeltaSeconds) override                   // this machine, every frame
	{
		Super::Tick(DeltaSeconds);
		Mesh->SetVisibility(Hp > 0);
	}
};
```

- **A method marked `VIEW_CALL()`**, called where the cause is: each machine runs it once, after the tick has run there, as
  it predicts it; `VIEW_CALL(Verified)` once the server has confirmed the tick. What it's called with is worked out at that
  line. It runs once, so what a machine that joins later must see goes in `Tick`. C++ has no way to run a lambda of a method
  that only the match runs, so an effect always has a method.
- **A method marked `ON(Event, Local)`** hears an event of the match on this machine, as this machine predicted the tick: a rollback
  may take it back, so let it start an effect, not count. A method marked `ON(Event, Local, Verified)` hears it once the server confirmed
  the tick. Network rollback can't take that confirmation back. Playing a [recording](testing.md)
  can deliver the event again.
- **A `Tick`** runs on this machine every frame, reading the match's fields as this frame has them: a health
  bar, a panel shown while something is true, a model's wobble.
- **A member with no `UPROPERTY`** is this machine's: never sent, rolled back or checked. Only this machine's code reads and
  writes it.

## Show or hide an object

Keep a field of the match that says which object is seen, and set both from it in a `Tick`:

```cpp
UCLASS()
class ARacket : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() bool bRaised = false;                                 // the match's
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Up;   // two components, one for each pose
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Down;

	ARacket()
	{
		Up = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Up"));
		Up->SetupAttachment(RootComponent);
		Down = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Down"));
		Down->SetupAttachment(RootComponent);
	}

	COMMAND(WithOwnership) void Lift(bool bUp) { bRaised = bUp; }

	virtual void Tick(float DeltaSeconds) override                    // this machine, every frame
	{
		Super::Tick(DeltaSeconds);
		Up->SetVisibility(bRaised);
		Down->SetVisibility(!bRaised);
	}
};
```

Every frame shows the field as it is now: from this machine's first frame, for a player who joins later, and after a
prediction the server didn't agree with. Code that runs once, when the field changes, misses all three. Keep that for what
plays once, such as a sound.

This only shows and hides. When another object has to feel it (a collider that should stop touching, simulated code that
should stop), it's the match's to change, in your simulated code.

## Motion between ticks is drawn for you

The match runs a fixed number of ticks a second, and the screen draws more frames than that. Each frame, what you read of
the match is already blended between its last two ticks, so you never write that smoothing yourself:

| Where the value is | What a frame sees |
|---|---|
| A simulated object's position, rotation and scale | Blended. After a wrong prediction, position and rotation also ease to the right place |
| A field with a decimal number, a vector of them, a rotation or a color | Blended |
| Such a field inside a struct that is itself a field | Blended |
| A whole number or a vector of them, a bool, an enum or text | The latest tick's value |
| **Anything in a list, an array, a map or a set**, decimal numbers and vectors too | The latest tick's value |

**So a whole number or a bool changes before the object gets there.** On the frame where `grounded` turns true, the character
is still drawn a little above the floor, up to a tick behind. A landing effect placed at the object's position, or a test that
reads both, sees them disagree. Compare the two in simulated code, where they are of the same tick, and keep the answer
in a field.

**What another player spawns is drawn from where it began.** Their input reaches your machine a moment late, so a ball they
kicked has already flown some way when you first hear of it. It still appears where they kicked it, then catches up with
where the match has it, 180 ms at most. It takes the straight way there, so a ball that bounced meanwhile cuts that corner.
To show one where it already is instead, [snap it](spawning.md#teleporting) as it spawns, in the match's early spawned event.

A collection isn't blended because its items come and go: item 3 may be another thing than item 3 of the tick before.
Something that moves and is kept in one is therefore drawn in steps, 30 times a second at 30 ticks.

**Make each thing that moves a simulated object of its own.** Thrown crates are the usual case. Instead of one list with
every crate's position, spawn a crate for each:

```cpp
UCLASS()
class AThrownCrate : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() FVector Velocity = FVector::ZeroVector;

	SIMULATE() void Fly()
	{
		Velocity += FVector(0, 0, -981) * Match::DeltaTime();
		AddActorWorldOffset(Velocity * Match::DeltaTime());  // every frame draws it between two ticks
	}
};
```

[Spawn](spawning.md) one when it's thrown, and visit them all with `Match::FindAll<T>()`. A crate that lies still costs little to
keep. A body of the match's [physics](physics.md) is blended the same way.

- **Keep a position in decimal numbers.** One kept as whole millimeters or whole degrees is shown in steps. The match
  gives every machine the same decimal results, so there's no need to round for that.
- **Keep an angle as a rotation**, or [mark the field](#smooth-corrections-on-a-model-you-place-yourself). A plain number
  going from 359 to 1 is blended through 180.
- **A jump on purpose**, like a teleport or a round starting over, is blended too. `TeleportTo(Location, Rotation)` shows the new place at once.
- **Collections stay right for what doesn't move**: scores, an inventory, which walls are broken.

## Smooth corrections on a model you place yourself

The simulation already smooths prediction errors on the position and rotation of simulated transforms and physics
bodies. If the engine places the model for you, there's nothing to add. Scale gets ordinary interpolation between ticks.

For a model you place yourself, mark the **match fields** that hold its position and rotation. Suppose your
simulation tracks the tip of a crane. Here's how to place a visual child called Hook at that tip every frame.

```cpp
UCLASS()
class ACrane : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(meta = (Position)) FVector Tip = FVector::ZeroVector;
	UPROPERTY(meta = (Rotation)) FQuat Turn = FQuat::Identity;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> Hook;

	ACrane()
	{
		Hook = CreateDefaultSubobject<USceneComponent>(TEXT("Hook"));
		Hook->SetupAttachment(RootComponent);
	}

	virtual void Tick(float DeltaSeconds) override
	{
		Super::Tick(DeltaSeconds);
		Hook->SetRelativeLocationAndRotation(Tip, Turn);
	}
};
```

Use an `FVector`, an `FVector2D` or a `float` for `Position`, and an `FQuat` for `Rotation`
(`Turn = FRotator(0, Yaw, 0).Quaternion();`).
Rotations take the shorter arc. A field's name alone has no effect.

When a prediction is wrong, the match corrects immediately. The next frame keeps the hook where you saw it
and eases out the difference. How long that takes follows the connection: half the error is gone in about 0.7 of the time
your machine runs ahead of the server, so some 25 ms at a ping of 10, and never more than 75 ms. The rest goes at a steady speed, so the hook is where the match has
it after about 2.4 times that, 180 ms at most, unless another one adds to it. New motion still shows up as usual.
Read the marked fields directly each frame. Adding another smoothing step would make the hook lag.
Unmarked floating-point fields still blend between ticks but can jump on a correction.

An object that another player's late input spawned eases the same way, from the values the marked fields had in the tick
that made it.

If you use sharding or a prediction range, a marked 2D or 3D position can also determine where the entity is.
The first eligible position takes priority over the transform. Mark the entity's world position first if you
also track a local offset like the crane tip.

For a teleport, call `TeleportTo(GetActorLocation(), GetActorRotation())` in the match to clear the error and show the new
pose immediately.

## Make corrections softer or sharper

The **correction smoothing** says how softly an object moves to its right place after a wrong prediction: `1`, the default,
adapts to the player's ping, `2` takes twice as long and `0` jumps at once. It covers everything the simulation smooths and
changes only what this machine shows, so each player can have their own.

```cpp
GetGameInstance()->GetSubsystem<UPurrMatch>()->SetCorrectionSmoothing(0.5f); // a Blueprint node too
```

The value it starts with is **Project Settings > Plugins > PurrNet Cheetah > Correction Smoothing**.

## Reacting when a field changes

To run code when a simulated field changes, bind a field-change handler instead of polling the previous value. It runs in the match, or on this machine when it hears the change.

```cpp
UCLASS()
class AForge : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() float Heat = 0;
	UPROPERTY() int32 Transitions = 0;
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> OverheatSound;

	ON_CHANGED(Heat) void Count(float Was)
	{
		if (Heat > Was) Transitions++;
	}

	ON_CHANGED(Heat, Local, Verified) UFUNCTION() void Warn(float Was, float Now)
	{
		if (Now >= 100 && Was < 100) UGameplayStatics::PlaySoundAtLocation(this, OverheatSound, GetActorLocation());
	}
};
```

A field-change handler takes nothing, what the field **was** (as `OnRep_Hp(int32 OldHp)` does), or what it was and what it is
now. It hears a number, a `bool`, an enum, a vector, a rotation, a color, an `FPlayerID`, a pointer to a simulated Actor, or a
`USTRUCT` of those. In a Blueprint, **On Heat Changed (Simulated)** and **(Local)** are its events, listed for each variable.

## A line left in the match

In the match's code, a line that reaches Unreal's objects or plain C++ (an Animation Blueprint, an audio component, a widget, a plain Actor) is refused at its line.

```cpp
ON(Damage) void Hurt(const FDamage& Damage)
{
	Hp -= Damage.Amount;
	Mesh->GetAnimInstance()->Montage_Play(Flinch);   // error (PUE0006): Mesh is this machine's. Put it in a
}                                                    // VIEW_CALL() method called here, an ON(Damage, Local) one or Tick
```

## A View with a name

A method marked `VIEW_CALL()` is a View you call: where the match's code calls it, the call is a A `VIEW_CALL()` method around that
call. Write it for an effect several places start, or one with more than a line to it.

- Its body is this machine's, as a View's lambda is: it reaches Unreal's objects or plain C++ (an Animation Blueprint, an audio component, a widget, a plain Actor) and changes nothing of the match.
- Its arguments are worked out in the match, at the call, and handed to it: numbers, bools, text, enums and vectors.
  A parameter's default is sent where the call leaves it out.
- Called on another class that derives from `ASimulatedActor`'s object, it runs on that object, on each machine that shows it.
- A static one needs no object: call it from any of the match's code.
- `VIEW_CALL(Verified)` waits until the server has confirmed the tick, at every call.
- Called from this machine's own code (a `Tick`, a method marked `ON(Event, Local)`, a View's lambda), it is a plain call.
- It returns nothing.

Mark it and make it a `UFUNCTION()`, as Unreal finds it by its name. In a Blueprint it's a Custom Event with a **Match View
Call** node right after it. A `BlueprintImplementableEvent` that's marked is one a Blueprint draws and the match's C++ calls.
It takes `FString`, vectors, rotations, colors, an `FPlayerID`, pointers to simulated Actors and a `USTRUCT` of those too.

```cpp
USTRUCT()
struct FDamage : public FMatchEvent
{
	GENERATED_BODY()
	UPROPERTY() int32 Amount = 0;
};

UCLASS()
class AScoreboard : public ASimulatedActor
{
	GENERATED_BODY()
public:
	VIEW_CALL() UFUNCTION() static void Flash(const FString& Who, int32 Hp)
	{
		UE_LOG(LogTemp, Display, TEXT("%s at %d"), *Who, Hp);
	}
};

UCLASS()
class AKnight : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY() int32 Hp = 10;
	UPROPERTY() FString Title = TEXT("Knight");
	UPROPERTY(EditAnywhere) TObjectPtr<AKnight> Rival;
	UPROPERTY(EditAnywhere) TObjectPtr<UAnimMontage> Flinch;
	UPROPERTY(EditAnywhere) TObjectPtr<UAnimMontage> Stagger;
	UPROPERTY(EditAnywhere) TObjectPtr<USoundBase> CheerSound;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkeletalMeshComponent> Mesh;

	VIEW_CALL() UFUNCTION() void PlayHit(int32 Amount) { Mesh->GetAnimInstance()->Montage_Play(Amount > 3 ? Stagger : Flinch); }
	VIEW_CALL() UFUNCTION() void Cheer(float Loud) { UGameplayStatics::PlaySoundAtLocation(this, CheerSound, GetActorLocation(), Loud); }
	VIEW_CALL(Verified) UFUNCTION() void PlayDeath() { Mesh->SetSimulatePhysics(true); }   // once the server confirmed it

	ON(Damage) void Hurt(const FDamage& Damage)          // the match
	{
		Hp -= Damage.Amount;
		PlayHit(Damage.Amount);                          // this knight's Actor, on each machine
		if (Rival) Rival->Cheer(0.5f);                   // ...the other knight's Actor
		AScoreboard::Flash(Title, Hp);                   // ...no Actor
		if (Hp <= 0) PlayDeath();
	}
};
```

## Static views

A view over many Actors is a loop in any Actor's `Tick`, a HUD's or a subsystem's: they are Actors of the level, so
`for (TActorIterator<AKnight> It(GetWorld()); It; ++It)` finds each knight this machine shows, with its match fields as this
frame has them. For thousands of them, `UPurrMatch::CopyTo` reads one field of them all in one call, and in a
Blueprint the **Copy Match Field** node does.

## What a view doesn't do

A view shows; it doesn't move, switch off or make what the match holds.

In `Tick`, an `ON(..., Local)` or a `VIEW_CALL()` method, a line that moves the simulated Actor, destroys it or writes a match
field is an error (PUE0006). Move a component of it that only shows (a mesh on the root), or do it in the match's code.
