#pragma once

#include "CoreMinimal.h"
#include "Simulated.h"
#include "PurrCar.generated.h"

/** Which of a car's wheels its engine turns. */
UENUM(BlueprintType)
enum class EPurrCarDrive : uint8 { Rear, Front, All };

/**
 * Drives a car: beside a Purr Body with Purr Wheels, simulated code says what the pedals and the steering wheel do, and
 * each wheel is given its motor, its brake and its angle. Car->Throttle = 1; Car->Steer = -0.5f; They stay so until they're
 * set again. The wheels ahead steer, and the handbrake holds those behind. What code gives a car's wheels itself is
 * overwritten.
 */
UCLASS(Blueprintable, ClassGroup = (Purr), meta = (BlueprintSpawnableComponent))
class PURR_API UPurrCarComponent : public USimulatedComponent
{
	GENERATED_BODY()

public:
	/** 1 is all of it, and -1 backward. Against the way the car goes it brakes first. */
	UPROPERTY(BlueprintReadWrite, Category = "Pedals")
	float Throttle = 0;
	/** 1 is all the way to the right, -1 to the left. */
	UPROPERTY(BlueprintReadWrite, Category = "Pedals")
	float Steer = 0;
	/** 0 to 1. */
	UPROPERTY(BlueprintReadWrite, Category = "Pedals")
	float Brake = 0;
	/** Locks the wheels behind, and the tail slides out in a turn. */
	UPROPERTY(BlueprintReadWrite, Category = "Pedals")
	bool bHandbrake = false;

	/** Which wheels the motor turns. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine")
	EPurrCarDrive Drive = EPurrCarDrive::Rear;
	/** 4000 is 144 kilometers an hour. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = 0, Units = "cm/s"))
	float TopSpeed = 4000;
	/** How fast it goes backward at most. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = 0, Units = "cm/s"))
	float ReverseSpeed = 1000;
	/** In cm/s, each second, while its tires hold. Less and less near its top speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Engine", meta = (ClampMin = 0))
	float Acceleration = 600;

	/** How fast it slows with Brake at 1: in cm/s, each second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Brakes", meta = (ClampMin = 0))
	float BrakeForce = 900;

	/** How far its front wheels turn, standing still. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = 0, ClampMax = 90, Units = "deg"))
	float SteerAngle = 35;
	/** ...and at its top speed. In between it's by how fast the car goes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = 0, ClampMax = 90, Units = "deg"))
	float SteerAngleAtTopSpeed = 8;
	/** How fast its front wheels are turned, in degrees a second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Steering", meta = (ClampMin = 0))
	float SteerSpeed = 120;

	/** How much stiffer than its springs it is against leaning in a turn: 0 for its springs alone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grip", meta = (ClampMin = 0))
	float AntiRoll = 0.5f;
	/** How much heavier it's pressed on the road at its top speed: 0.3 is by three tenths of its weight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Grip", meta = (ClampMin = 0))
	float Downforce = 0.3f;

	/** How fast it goes ahead, in cm/s: below 0 backward. */
	UPROPERTY(BlueprintReadOnly, Category = "Cheetah|Car")
	float Speed = 0;
};
