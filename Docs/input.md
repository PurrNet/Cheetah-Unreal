<!-- Written by the framework's docs tool from its shared page input.md: edit that page and write it again, not this file. -->

# Input in a simulated game

Your simulated code reads the players' input, and you write no networking for it. Each tick every player's input is
sent. A guest predicts its own movement immediately. If its input arrives after the server ran that
tick, the guest rolls back to the server's result. Keep steering in input. For a one-off request that
can run on a later tick, such as buying an item, send a [command](commands.md) and check the price
and balance when the server runs it.

**A press that reaches the match too late still counts, a moment later.** A long frame or a slow
connection can hold up a short tap until the match has run all its ticks with the button up. The
button is then pressed again for one tick, in one of that player's next inputs, so the match has the
tap once. It goes with the rest of that input: the player's aim by then, not the one they had. A
press from more than a second ago is dropped. This holds for each bool of an input and each key or
button simulated code reads. One marked absolute says what is, so it isn't pressed again, and one that
[adds up](#adding-up-between-ticks) is in a later tick anyway. The player who pressed it may see their
kick start, stop and start again. Count kicks from match state or [verified events](events.md).

**A held button can also stay down on the server.** If the release arrives late, the server can keep
using the last sample it received. The 0.15 second timeout and the rules for absolute and unpredicted
fields apply when a guest predicts another player's input. They do not expire input on the server.
For one action per press, check for a change from up to down in the match. For an action with a
maximum duration, enforce that limit in match ticks even if the player keeps holding the button.

**A remote hold can flicker or disappear.** When a guest predicts more than 0.15 seconds ahead, the
latest predicted tick can show a release even while incoming samples still say held. If every frame
stays that far ahead, the guest may never see the hold in the predicted view.
Mark a field absolute if retaining the last value suits the game, such as a
selected tool or an aim direction. Count actual releases from verified events.

For example, a raft can stop predicting forward motion but keep showing the paddle stroke.
Copy the same button into an ordinary movement field and an absolute field for the animation.
Drive movement only from the ordinary field. The animation then keeps the last known pose
until the release arrives. If the animation can wait for confirmation, use verified start and
stop events instead of sending a second field.

**A guest's first tick can read false while the button is held.** The server can run the
player's object before it has input for that tick. Until it has a sample, the button reads
false. If the next tick reads true, both a counter starting with `previous = false` and one
that waits for a false tick count a press. They differ only when the first tick reads true.

To ignore a button held through spawn, start with the action disabled in the local controls.
Send false until your own player object is ready and you see the button up on that device.
Then send the button normally. Reset this rule on each spawn. A tap before you enable the
action is ignored too.

A button let go and pressed again before the next sample is two presses: the match reads it up for one tick, and down
in the next. Pressed several times before one sample, it is still one more press.

Keep a kick in input if it only makes sense at the instant of contact. For an action that can wait,
like a survey ping, send one reliable [command](commands.md) per press from the local controls,
as in the cheer example. Check ownership, range and cooldown when the command runs. A delayed
ping then uses the player's position at that later tick.

## Whose input it is

A method that runs for an object reads the input of **the player who owns the object**, on every machine. An object
nobody owns reads **the host's**.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Turret.generated.h"

UCLASS()
class ATurret : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) float Speed = 90;

	SIMULATE(WithOwner) void Turn()                      // reads the owner's keys, mouse and camera
	{
		const float Way = Input::IsKeyDown(EKeys::D) - Input::IsKeyDown(EKeys::A);
		AddActorWorldRotation(FRotator(0, Way * Speed * Match::DeltaTime(), 0));
	}
};
```

In a game of one player that is the player's. In a game of several, give each player's object its owner where you
make it. Its children get the same owner ([Owners](spawning.md#its-children-get-the-owner-too)), so a hand or a weapon
under it reads that player's input too:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Turret.h"
#include "TurretSpawner.generated.h"

UCLASS()
class ATurretSpawner : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) TSubclassOf<ATurret> TurretClass;

	ON(PlayerJoined) void AddPlayer(FPlayerID Player)
	{
		for (ATurret* Theirs : Match::FindAll<ATurret>())
		{
			if (Theirs->OwnerId == Player) return;       // they came back, and still have it
		}

		ATurret* Turret = Match::Spawn(TurretClass, GetActorLocation(), FRotator::ZeroRotator);
		Turret->GiveOwnership(Player);                   // their input turns it
	}
};
```

When a player leaves, they let go of everything they held, on that tick: for an object they still own a held key or
button goes up, as if they had released it, and an input's fields are back at their defaults. A field marked
absolute (where they aim, the weapon they chose) keeps its last value, unless it is a button.
To take the object out of the match, see
[Removing it when they leave](spawning.md#removing-it-when-they-leave).

A `Tick` reads **this machine's** input, this frame's: it only shows.

Mark the method `SIMULATE(WithOwner)` so it runs for the Actors a player owns. One that reads input for Actors nobody owns
reads the host's.

A menu button that changes the match sends a command instead: [Commands](commands.md).

## What a cheater can send

A player's machine sends its input, so a changed game can send any number. Every machine repairs what comes in before your
code reads it:

- **Never NaN or infinity**: each becomes 0.
- **Sticks, triggers and keys stay in range**: each axis from -1 to 1, a trigger from 0 to 1.
- **What has no range isn't cut**: how far the mouse moved, where it points, and the camera.

The range is each axis's own. W and D held together are `(1, 1)`, which is longer than 1, so limit the length where
diagonal movement shouldn't be faster. Check rules, like a cooldown or a price, in the match.

**An Input Action is limited by its mappings.** One whose keys, in all your Mapping Contexts, are sticks, triggers, keys and
buttons gives -1 to 1 an axis. One with the mouse or touch, with a modifier that makes it larger (a Scalar above 1), or set to add its
keys up (Cumulative) can give any number, and so can one that only your code maps. The build reads this from your assets, so
rebind while playing to keys of the same kind: a stick's action rebound to the mouse is cut at 1.

**Your own input's fields have no range.** Limit each where you read it.

## Input Actions and keys

Your simulated code reads **the same Input Actions as any Unreal character's**: mappings, modifiers, triggers and rebinding
are Enhanced Input's own. Choose the assets in Details, and add the Mapping Context in your Player Controller or Pawn as
always. Each player sends what the actions your code reads come to, and nothing else.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Walker.generated.h"

class UInputAction;

UCLASS()
class AWalker : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) TObjectPtr<UInputAction> MoveAction;   // an Axis2D (Vector2D) action
	UPROPERTY(EditAnywhere) TObjectPtr<UInputAction> JumpAction;
	UPROPERTY(EditAnywhere) float Speed = 500;
	UPROPERTY() int32 Jumps = 0;

	SIMULATE(WithOwner) void Walk()
	{
		const FVector2D In = Input::Axis2D(MoveAction);
		AddActorWorldOffset(FVector(In.Y, In.X, 0) * Speed * Match::DeltaTime());
		if (Input::Started(JumpAction)) Jumps++;
		if (Input::IsKeyDown(EKeys::LeftShift)) AddActorWorldOffset(FVector(In.Y, In.X, 0) * Speed * Match::DeltaTime());
	}
};
```

| You write | The simulation reads |
|---|---|
| `Input::Axis(Action)`, `Axis2D`, `Axis3D` | the action's value |
| `Input::Triggered(Action)` | each tick it is triggered |
| `Input::Started(Action)`, `Completed(Action)` | the first of those ticks, and the one after the last |
| `Input::IsKeyDown(EKeys::W)`, `WasKeyJustPressed`, `WasKeyJustReleased` | a key, a mouse button (`EKeys::LeftMouseButton`) or a gamepad's (`EKeys::Gamepad_FaceButton_Bottom`), with no asset |
| `Input::Axis(EKeys::Gamepad_LeftTriggerAxis)`, `Axis2D(EKeys::Gamepad_Left2D)` | the gamepad's triggers and sticks |
| `Input::Axis2D(EKeys::Mouse2D)`, `Axis(EKeys::MouseWheelAxis)` | what the mouse moved since the last tick |

In a Blueprint they are the nodes **Match Action Axis 2D**, **Match Action Started**, **Match Is Key Down** and the rest,
under **Cheetah > Input**.

- An action left empty in Details is a warning in the Output Log, and reads as never pressed.
- An action mapped to the mouse or its wheel has everything they moved since the last tick, as `EKeys::Mouse2D` has.
- The actions need Enhanced Input's player input class, which new projects have: **Project Settings > Engine > Input > Default
  Player Input Class**. The Output Log says so where it's another.

**Refused, with what to write instead:**

- **An action that isn't this Actor's own property** (another Actor's, a local): give the class a `UPROPERTY` for it.
- **Input in a `COMMAND`**: it runs for what a player sent. Read it where you send the command, and send the answer.
- **Input in a method that waits** (`FMatchTask`): it is one tick's. Keep what it needs in a property a `SIMULATE` method sets.

## The camera and the pointer

Simulated code asks where the owner looks and points with the names a Player Controller has. Their machine works
it out, and it is sent as their input, so every machine has the same answer:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Archer.generated.h"

UCLASS()
class AArcher : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() FVector Target = FVector::ZeroVector;
	UPROPERTY() FVector Aim = FVector::ForwardVector;

	SIMULATE(WithOwner) void Look()
	{
		const FRotator Control = Input::GetControlRotation();        // the way the player aims
		SetActorRotation(FRotator(0, Control.Yaw, 0));
		Aim = Control.Vector();
		FHitResult Hit;
		if (Input::GetHitResultUnderCursor(ECC_Visibility, false, Hit)) Target = Hit.ImpactPoint;
	}
};
```

| Of the player whose Actor it is | |
|---|---|
| `GetControlRotation()` | how the Player Controller is turned |
| `GetPlayerViewPoint(Location, Rotation)` | where the camera is, and how it is turned |
| `GetHitResultUnderCursor(Channel, false, Hit)`, `GetHitResultAtScreenPosition(At, Channel, false, Hit)` | the first of the match's collision there |
| `DeprojectMousePositionToWorld(From, Way)`, `DeprojectScreenPositionToWorld(X, Y, From, Way)` | the ray through a pixel. `false` while the pointer isn't over the game |
| `ProjectWorldLocationToScreen(Place, At)` | the pixel a place is seen at. `false` behind the camera |
| `GetMousePosition(X, Y)`, `GetViewportSize(X, Y)` | in pixels |

Turn the camera in plain code, every frame, as any Player Controller or Spring Arm does. It isn't part of the match, so it
never waits for a tick and a correction never moves a player's aim. `FPlayerCamera::Of(Player)` is any player's camera, in any
simulated code: [Who sees what](visibility.md).

When a guest joins, the match can run ticks before their first camera sample arrives: the camera is at the origin, looking
along +X. For a shot that has to be right in those ticks, use the Actor's own `GetActorForwardVector()`.

## Touch

A finger is a key, `EKeys::TouchKeys[ETouchIndex::Touch1]` to `Touch10`, and has a place on the screen:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Swiper.generated.h"

UCLASS()
class ASwiper : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Taps = 0;
	UPROPERTY() FVector2D Dragged = FVector2D::ZeroVector;
	UPROPERTY() FVector2D Last = FVector2D::ZeroVector;
	UPROPERTY() FVector Target = FVector::ZeroVector;

	SIMULATE(WithOwner) void Feel()
	{
		float X = 0, Y = 0;
		bool bPressed = false;
		Input::GetInputTouchState(ETouchIndex::Touch1, X, Y, bPressed);
		const FVector2D At(X, Y);
		if (Input::WasKeyJustPressed(EKeys::TouchKeys[ETouchIndex::Touch1])) Taps++;
		else if (bPressed) Dragged += At - Last;
		Last = At;
		FHitResult Hit;
		if (Input::GetHitResultUnderFinger(ETouchIndex::Touch1, ECC_Visibility, false, Hit)) Target = Hit.ImpactPoint;
	}
};
```

Write which finger in the code, not in a variable: the player's input sends the ones your code names. **Use Mouse for Touch** in
Project Settings > Engine > Input tries it with the mouse, as in the rest of Unreal.

## Input from your own script

When a value is worked out by your own code (mouse look with your own smoothing, an on-screen joystick, an aim
assist), that code sets the input itself:

Say what the input holds in a struct of its own:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Pilot.generated.h"

USTRUCT(BlueprintType)
struct FPilotInput : public FMatchInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, meta = (Absolute)) float Yaw = 0;            // where they face: a guess keeps it
	UPROPERTY(BlueprintReadWrite) FVector2D Move = FVector2D::ZeroVector;
	UPROPERTY(BlueprintReadWrite, meta = (DontExtrapolate)) bool bJump = false;    // a guess lets go of it at once
};

UCLASS()
class APilot : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere) float Speed = 500;
	UPROPERTY() int32 Jumps = 0;
	FVector2D Stick = FVector2D::ZeroVector;                                   // no UPROPERTY: this machine's own

	virtual void Tick(float DeltaSeconds) override;                            // plain Unreal, every frame

	SIMULATE(WithOwner) void Fly(const FPilotInput& In);                       // the owner's, on every machine
};
```

`Tick` fills it and hands it over each frame, and `Fly` runs with it once a tick:

```cpp
#include "Pilot.h"

#include "GameFramework/PlayerController.h"

void APilot::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!IsOwner() || !Player) return;
	const FVector2D Wants(Player->IsInputKeyDown(EKeys::W) - Player->IsInputKeyDown(EKeys::S), Player->IsInputKeyDown(EKeys::D) - Player->IsInputKeyDown(EKeys::A));
	Stick = FMath::Vector2DInterpTo(Stick, Wants, DeltaSeconds, 8);
	FPilotInput In;
	In.Yaw = Player->GetControlRotation().Yaw;
	In.Move = Stick;
	In.bJump = Player->IsInputKeyDown(EKeys::SpaceBar);
	Session::SetInput(In);
}

void APilot::Fly(const FPilotInput& In)
{
	const FRotator Facing(0, In.Yaw, 0);
	AddActorWorldOffset(Facing.RotateVector(FVector(In.Move.X, In.Move.Y, 0)) * Speed * Match::DeltaTime());
	SetActorRotation(Facing);
	if (In.bJump) Jumps++;
}
```

A headset, a hand or anything else that's tracked goes in a `TrackedTransform`: [VR](vr.md).

### Adding up between ticks

Frames and ticks don't line up: a tick can cover several frames, and a frame several ticks. That matters for what
**happened** in a frame: how far the mouse moved, how many steps the wheel turned, a tap. Mark such a field
`Accumulate`. Each time you set the input it's added to what waits, the next tick takes the whole sum, and the tick
after that has zero (`false` for a bool). So give it what is new in this frame, and never keep a total or reset one.

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Turret.generated.h"

USTRUCT(BlueprintType)
struct FTurretInput : public FMatchInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, meta = (Accumulate)) float Turn = 0;         // how far, since the last tick
	UPROPERTY(BlueprintReadWrite, meta = (Accumulate)) bool bFire = false;     // true in one tick
};

UCLASS()
class ATurret : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() float Yaw = 0;
	UPROPERTY() int32 Shots = 0;

	virtual void Tick(float DeltaSeconds) override;                            // plain Unreal, every frame

	SIMULATE(WithOwner) void Aim(const FTurretInput& In)                       // the owner's, on every machine
	{
		Yaw += FMath::Clamp(In.Turn, -4.0f, 4.0f);                             // no faster than 4 degrees a tick
		SetActorRotation(FRotator(0, Yaw, 0));
		if (In.bFire) Shots++;
	}
};
```

The Actor's own `Tick`, on its player's machine, sets it:

```cpp
#include "Turret.h"

#include "GameFramework/PlayerController.h"

void ATurret::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!IsOwner() || !Player) return;
	float X = 0, Y = 0;
	Player->GetInputMouseDelta(X, Y);
	FTurretInput In;
	In.Turn = X;                                                               // this frame's
	In.bFire = Player->WasInputKeyJustPressed(EKeys::LeftMouseButton);
	Session::SetInput(In);
}
```

For plain mouse look, keep sending where they face, marked absolute, as above. An input that comes late then costs
nothing, as the next one says it all. Adding up is for taps, and for movement the simulation has a say in: a turn limit,
recoil, a weapon that is heavy to swing.

### Several inputs

A game can have as many inputs as it has things to say: how a player moves in one, where they aim in another. Each is set
on its own, by whichever of your scripts knows it, and setting one leaves the others as they were.

Simulated code takes those it wants, in any order:

```cpp
#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "Hover.generated.h"

USTRUCT(BlueprintType)
struct FMoveInput : public FMatchInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite) FVector2D Direction = FVector2D::ZeroVector;
	UPROPERTY(BlueprintReadWrite, meta = (DontExtrapolate)) bool bJump = false;
};

USTRUCT(BlueprintType)
struct FAimInput : public FMatchInput
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, meta = (Absolute)) float Yaw = 0;
	UPROPERTY(BlueprintReadWrite, meta = (DontExtrapolate)) bool bFire = false;
};

UCLASS()
class AHover : public ASimulatedActor
{
	GENERATED_BODY()

public:
	UPROPERTY() int32 Shots = 0;

	SIMULATE(WithOwner) void Move(const FMoveInput& Move)                      // only how they move
	{
		AddActorWorldOffset(FVector(Move.Direction.X, Move.Direction.Y, 0) * 500 * Match::DeltaTime());
	}

	SIMULATE(WithOwner) void Shoot(const FAimInput& Aim, const FMoveInput& Move) // both
	{
		SetActorRotation(FRotator(0, Aim.Yaw, 0));
		if (Aim.bFire && !Move.bJump) Shots++;
	}
};
```

Each tick sends the inputs simulated code takes, all in one message of about 1 KB at most. One that nothing takes isn't sent.

### What to know

- **The last value you set is what every tick sends**, until you set another. So set totals (the yaw). What the mouse
  moved this frame goes in a field that [adds up](#adding-up-between-ticks).
- **What adds up is in exactly one tick.** When a player's input comes too late for its tick, that tick has zero in the
  field, and one of the player's next inputs has what it missed. It's the same for what the mouse and its wheel moved
  when simulated code reads them itself. A bool is true if any of them was. What you set before
  the match started isn't in it.
- **A bool that belongs to a number needs care.** The bool stays true until it's sampled and the number is the last
  you set, so `place = true` with `slot = 2` in one frame and `slot = 5` in the next sends the tap with slot 5. Send
  the two together as a [command](commands.md), or change the number only once the tap has been sampled.
- **During a match, a bool stays true until sampled locally.** A sample belongs to a tick. If your
  player object spawns later, it cannot read that earlier sample. To accept a tap during loading,
  keep it in your local controls until your own player object is ready, then submit it once.
  Clear the pending tap if you leave. To test startup, log the value on the object's first tick
  as well as the frame when you pressed the button.
- An input holds numbers, bools, vectors and enums. Simulated code can still read the devices beside it.
- **A guest predicts other players' input** from their last samples so their objects move on without waiting.
  A guess keeps each field for 0.15 seconds and then lets it go back to its default, as if they let go. A field that
  says where or which (where they face, a weapon chosen) is marked absolute, and a guess keeps it however long it goes
  on. One that a guess should let go of at once (a jump button, so it isn't held down for others) is marked not to
  extrapolate. One that adds up has zero in a guess.

- The first local sample uses the values still held when the match starts. A press released in
  the menu before the match starts does not carry over. A tap during connection can reach a
  tick before the first frame showing your player.

- `Session::SetInput` with a struct that isn't the match's input returns `false`, and the Output Log says which one is.
- A pointer to a simulated Actor can be a field (`UPROPERTY() TObjectPtr<AHero> Target;`). A field with no `UPROPERTY` stays
  on this machine.
- In a Blueprint: **Set Input** (Cheetah > Input) in Event Tick, and the event **Simulated Tick (Pilot Input)**, which has the
  struct on its **Input** pin. With no C++, the struct is a Structure you make in the Content Browser, listed the same way.

## Where the simulation differs

- **A tick, not a frame.** A key going down is true for one tick. A tap between ticks reaches the next local sample. A key
  let go and pressed again between two ticks goes up in the first and down in the second.
- **Whose input.** In your engine, input is this machine's. In simulated code it is the owner's, on every machine.
- **Losing the focus lets go.** When the game's window loses the focus, every key, mouse button and pad button that is
  held goes up, and stays up until the player presses it again.

- **One pad a machine.** A second gamepad on one machine isn't read.
