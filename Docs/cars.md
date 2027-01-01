<!-- Written by the framework's docs tool from its shared page cars.md: edit that page and write it again, not this file. -->

# Cars and wheels

A car is a body held up by its wheels. Each wheel looks for the ground under it, holds up its share of the car with a
spring, and grips with a tire that a motor turns and a brake stops. The match simulates it, so every player sees the
same car in the same place, rolled back and replayed with everything else.

`UPurrWheelComponent` is a wheel of the match's: Chaos Vehicles aren't the same on two machines.

## Setting it up

1. Make a Blueprint of your car's class. Its root is the car's body: a **Box** (Box Collision), or a mesh with collision.
2. **Add > Purr Body**, and set its Mass to about 1500.
3. **Add > Purr Wheel** for each wheel, under the root, where the wheel is at rest. Set its **Wheel Radius**, and **Suspension
   Max Raise** and **Max Drop**, how far it goes up and down from there.
4. Put each wheel's mesh under its Purr Wheel. It then rides the suspension, steers and turns with no code.

```
BP_Car
  Box              the root
    Hull           a Static Mesh
    FrontLeft      Purr Wheel
      FrontLeftMesh
  Body             Purr Body
```

## Driving it

```cpp
UCLASS()
class ACar : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrBodyComponent> Body;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrWheelComponent> FrontLeft;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrWheelComponent> FrontRight;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrWheelComponent> RearLeft;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrWheelComponent> RearRight;
	UPROPERTY(EditAnywhere) float Motor = 1500;              // newton meters, as the brakes
	UPROPERTY(EditAnywhere) float Brakes = 3000;
	UPROPERTY(EditAnywhere) float Steering = 30;
	UPROPERTY() float Turn = 0;

	ACar()
	{
		UBoxComponent* Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));   // #include "Components/BoxComponent.h"
		Box->SetBoxExtent(FVector(200, 90, 25));
		Box->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		RootComponent = Box;
		Body = CreateDefaultSubobject<UPurrBodyComponent>(TEXT("Body"));   // #include "PurrBody.h"
		Body->Mass = 1500;
		FrontLeft = Wheel(TEXT("FrontLeft"), FVector(130, -80, -25));
		FrontRight = Wheel(TEXT("FrontRight"), FVector(130, 80, -25));
		RearLeft = Wheel(TEXT("RearLeft"), FVector(-130, -80, -25));
		RearRight = Wheel(TEXT("RearRight"), FVector(-130, 80, -25));
	}

	SIMULATE(WithOwner) void Drive()
	{
		const float Gas = (Input::IsKeyDown(EKeys::W) ? Motor : 0) - (Input::IsKeyDown(EKeys::S) ? Motor : 0);
		const float Way = (Input::IsKeyDown(EKeys::D) ? Steering : 0) - (Input::IsKeyDown(EKeys::A) ? Steering : 0);
		const float Brake = Input::IsKeyDown(EKeys::SpaceBar) ? Brakes : 0;
		Turn = FMath::FInterpConstantTo(Turn, Way, Match::DeltaTime(), 90);

		RearLeft->SetDriveTorque(Gas);
		RearRight->SetDriveTorque(Gas);
		FrontLeft->SetSteerAngle(Turn);
		FrontRight->SetSteerAngle(Turn);
		FrontLeft->SetBrakeTorque(Brake);
		FrontRight->SetBrakeTorque(Brake);
		RearLeft->SetBrakeTorque(Brake);
		RearRight->SetBrakeTorque(Brake);
	}

private:
	UPurrWheelComponent* Wheel(const TCHAR* Name, const FVector& At)
	{
		UPurrWheelComponent* One = CreateDefaultSubobject<UPurrWheelComponent>(Name);   // #include "PurrWheel.h"
		One->SetupAttachment(RootComponent);
		One->SetRelativeLocation(At);
		One->WheelRadius = 35;
		return One;
	}
};
```

A C++ car sets its wheels up in its constructor, as above, and a Blueprint in its Components panel. Every setting in Details has a
`Get` and a `Set` in simulated code: `SetWheelRadius`, `SetSpringRate`, `SetSidewaysFriction` and the rest:

```cpp
UCLASS()
class AIcyRoad : public ASimulatedActor
{
	GENERATED_BODY()
public:
	ON(Spawned) void Freeze()
	{
		for (UPurrWheelComponent* Wheel : Match::FindAll<UPurrWheelComponent>())
		{
			FPurrWheelFriction Friction = Wheel->GetSidewaysFriction();
			Friction.Stiffness = 0.4f;
			Wheel->SetSidewaysFriction(Friction);
		}
	}
};
```

A torque and an angle stay until the next call. In a Blueprint each is a node.

## Purr Car

`UPurrCarComponent` drives a car for you, by its top speed and how quickly it gets there. Your code gives it the pedals.

1. **Add > Purr Car** to the car's Actor, beside its Purr Body. It finds the car's wheels itself.
2. Set it up in its Details, and give it the pedals each tick. In a Blueprint, drag it into the graph and use its **Set
   Throttle**, **Set Steer**, **Set Brake** and **Set Handbrake** from Event Simulated Tick. In C++:

```cpp
UCLASS()
class ARacer : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPurrCarComponent> Pedals;   // #include "PurrCar.h"

	ARacer() { Pedals = CreateDefaultSubobject<UPurrCarComponent>(TEXT("Pedals")); }   // and its body and wheels, as above

	SIMULATE(WithOwner) void Drive()
	{
		Pedals->Throttle = (Input::IsKeyDown(EKeys::W) ? 1 : 0) - (Input::IsKeyDown(EKeys::S) ? 1 : 0);
		Pedals->Steer = (Input::IsKeyDown(EKeys::D) ? 1 : 0) - (Input::IsKeyDown(EKeys::A) ? 1 : 0);
		Pedals->bHandbrake = Input::IsKeyDown(EKeys::SpaceBar);
	}
};
```

| Pedal | |
|---|---|
| Throttle | -1 to 1. Below 0 it brakes while the car still goes forward, and then goes backwards |
| Steer | -1 to 1. Above 0 is to the right |
| Brake | 0 to 1 |
| Handbrake | Locks the rear wheels, so the tail slides out |

| Setting | |
|---|---|
| Drive | which wheels the engine turns: Rear, Front or All |
| Top Speed, Reverse Speed | in centimeters a second: 4000 is 144 km/h |
| Acceleration, Brake Force | in centimeters a second, each second. The tires still have to hold |
| Steer Angle, Steer Angle At Top Speed | how far the front wheels turn standing, and at top speed, in degrees |
| Steer Speed | how quickly they turn there, in degrees a second |
| Anti Roll | how much the car resists leaning in a turn. 0 leaves it to the springs |
| Downforce | what presses the car onto the road at top speed: 1 is its own weight again |

- A pedal stays where it was until your code moves it.
- `Speed` is how fast the car goes forward, below 0 backwards. Read it anywhere, for a dashboard or a sound.
- Leave the wheels' drive torque, brake torque and steer angle alone: the Purr Car sets them every tick.

## What the wheel stands on

`IsGrounded()` says whether the wheel is on the ground, `GetGroundActor()` on what, `GetGroundForce()` how hard it presses, in
newtons, and `GetForwardSlip()` and `GetSidewaysSlip()` how much the tire slips.

```cpp
UCLASS()
class ADrift : public ASimulatedActor
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere) TObjectPtr<ACar> Car;
	UPROPERTY() float Points = 0;

	SIMULATE() void Score()
	{
		if (!Car) return;
		const UPurrWheelComponent* Rear = Car->RearLeft;
		if (Rear->IsGrounded() && FMath::Abs(Rear->GetSidewaysSlip()) > 0.3f) Points += Match::DeltaTime();
	}
};
```

## What this machine shows

What is attached under a wheel moves with it. `Tick`, a widget and a Blueprint's Event Tick read the same members, as the frame
shows them:

```cpp
void UDashboard::NativeTick(const FGeometry& Geometry, float DeltaSeconds)
{
	Super::NativeTick(Geometry, DeltaSeconds);
	Rpm->SetText(FText::AsNumber(FMath::RoundToInt(Car->RearLeft->GetRPM())));
	Skid->SetVolumeMultiplier(FMath::Abs(Car->RearLeft->GetSidewaysSlip()));
}
```

## What is refused

| You wrote | Write instead |
|---|---|
| `FrontLeft->SetDriveTorque(...)` in `Tick` (PUE0006) | Set it in a `SIMULATE` method, or in a [command](commands.md) |
| `FrontLeft->WheelRadius` in simulated code (PUE0006) | `FrontLeft->GetWheelRadius()` |
| `SetThrottleInput`, `SetRelativeLocation` of a wheel (PUE0007) | The message names what to write: `SetDriveTorque`, `SetRestLocation` |
| `SIMULATE` or `ON` in a class of your own derived from the wheel (PUE0003) | Write it in the car's class |

In the Output Log as the level is built: a wheel whose Actor has no Purr Body, one attached under another wheel, and a Purr
Car whose Actor has no Purr Wheel.

## Good to know

- **A parked car sleeps.** It is held where it stops, on a slope too, and costs almost nothing until something wakes it.
- **A wheel is a ray down to the ground.** Nothing touches it, and no trace finds it: the Actor's collision does that. It stands on
  what its **Wheel Trace Collision Responses** block.
- **A wheel's own rotation turns only its mesh.** It rolls along the Actor's X.
