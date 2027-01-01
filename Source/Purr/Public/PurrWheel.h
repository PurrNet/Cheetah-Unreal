#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Engine/EngineTypes.h"
#include "Simulated.h"
#include "PurrWheel.generated.h"

/**
 * How hard a tire holds by how much it slides, one way along the ground: it rises to ExtremumValue at ExtremumSlip, falls
 * to AsymptoteValue at AsymptoteSlip, and stays there. As Unity's WheelFrictionCurve.
 */
USTRUCT(BlueprintType)
struct FPurrWheelFriction
{
	GENERATED_BODY()

	/** How much it slides where it holds hardest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Friction", meta = (ClampMin = 0))
	float ExtremumSlip = 0.4f;
	/** How hard it holds there. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Friction", meta = (ClampMin = 0))
	float ExtremumValue = 1;
	/** How much it slides where it holds no less from there on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Friction", meta = (ClampMin = 0))
	float AsymptoteSlip = 0.8f;
	/** How hard it holds from there on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Friction", meta = (ClampMin = 0))
	float AsymptoteValue = 0.5f;
	/** What both values are times: 0 is ice. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Friction", meta = (ClampMin = 0))
	float Stiffness = 1;
};

namespace Purr
{
	/** A wheel in the match's own units, which are centimeters and kilograms: its torques' newton meters are 10,000 of them. */
	struct FWheelState
	{
		// Box3D.Wheel's (packages/box3d/box3d.purr)
		FVector3f Center = FVector3f::ZeroVector; // The top of its travel, on its Actor
		float Radius = 50, Mass = 20, DampingRate = 2500, SuspensionDistance = 30, ForceHeight = 0, Spring = 35000, Damper = 4500, TargetPosition = 0.5f;
		FPurrWheelFriction ForwardFriction, SidewaysFriction;
		int64 Category = 1, Mask = 0;
		bool bEnabled = true, bExpansionLimited = false, bGrounded = false;
		float MotorTorque = 0, BrakeTorque = 0, SteerAngle = 0;
		float Turned = 0, Spin = 0, Compression = 0, SprungMass = 0;
		FVector3f Point = FVector3f::ZeroVector, Normal = FVector3f::ZeroVector, Forward = FVector3f::ZeroVector;
		float Force = 0, ForwardSlip = 0, SidewaysSlip = 0;
		uint64 Ground[2] = { 0, 0 };
		// UPurrWheelComponent's in the match (compiler/unreal/lower.c): how its component is turned on its Actor, the size its
		// lengths are times, and the Actor's scale its place is
		FQuat4f Turn = FQuat4f::Identity;
		float Scale = 1;
		FVector3f Size = FVector3f::OneVector;

		float Raise() const { return SuspensionDistance * (1 - TargetPosition); }
		float Drop() const { return SuspensionDistance * TargetPosition; }
	};

	/** Which of its Actor's components this is, a wheel or a Physics Constraint: the same in the editor, in Play and in a build. */
	PURR_API uint64 ComponentKey(const UActorComponent& Of);
}

/**
 * A wheel of a simulated Actor that has a Purr Body, the same on every machine: a spring that holds the body up, and a tire
 * that a motor turns, a brake stops and the ground drags. Put it where the wheel is at rest, with the wheel's mesh attached
 * under it: this component goes up and down on its suspension, steers and rolls, and the mesh with it. The wheel rolls along
 * the Actor's X, and its suspension is along the Actor's Z.
 *
 * Simulated code drives it: FrontLeft->SetSteerAngle(30); RearLeft->SetDriveTorque(800); Every Get... reads in Tick and an
 * Event Graph too, as the last frame showed the wheel. Its settings are what the match makes it with.
 */
UCLASS(ClassGroup = (Purr), meta = (BlueprintSpawnableComponent), HideCategories = (Activation, AssetUserData, Collision, Cooking, Events, HLOD, LOD, Mobility, Physics, Rendering, Tags, Sockets, ComponentTick, Variable, Navigation, Replication, ComponentReplication))
class PURR_API UPurrWheelComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UPurrWheelComponent();

	/** From the middle of the wheel to the ground it rolls on. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (ClampMin = 0, Units = "cm"))
	float WheelRadius = 50;

	/** Only what it takes to spin it: the body weighs what the body weighs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (ClampMin = "0.00001", Units = "kg"))
	float WheelMass = 20;

	/** How its spin dies down by itself. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (ClampMin = "0.001"))
	float WheelDampingRate = 0.25f;

	/** Off, it finds no ground and holds nothing up. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Wheel", meta = (DisplayName = "Wheel Enabled"))
	bool bWheelEnabled = true;

	/** How far it goes up from where it is. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = 0, Units = "cm"))
	float SuspensionMaxRaise = 15;

	/** How far it goes down, where it hangs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = 0, Units = "cm"))
	float SuspensionMaxDrop = 15;

	/** In newtons a meter: a quarter of a 1500 kg car presses 3,700 N, which takes 35,000 of these 10.5 cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = 0))
	float SpringRate = 35000;

	/** In newtons for a meter a second. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (ClampMin = 0))
	float SuspensionDamping = 4500;

	/** How far above the bottom of the wheel the body is pushed by it. Higher, and a car leans less in a turn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (Units = "cm"))
	float SuspensionForceHeight = 0;

	/** It falls away from its body no faster than its spring and its weight take it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Suspension", meta = (DisplayName = "Suspension Expansion Limited"))
	bool bSuspensionExpansionLimited = false;

	/** The way it rolls: how a motor and a brake hold. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Friction")
	FPurrWheelFriction ForwardFriction;

	/** Across it: how it holds in a turn. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Friction")
	FPurrWheelFriction SidewaysFriction;

	/** It stands on what it blocks, and goes through the rest. */
	UPROPERTY(EditAnywhere, Category = "Ground")
	FCollisionResponseContainer WheelTraceCollisionResponses;

	/** The Actor this is a wheel of. */
	ASimulatedActor* GetOwner() const { return Cast<ASimulatedActor>(Super::GetOwner()); }
	template <typename T>
	T* GetOwner() const { return Cast<T>(Super::GetOwner()); }

	// What the match has of it. In simulated code as it is now, elsewhere as the last frame showed it

	/** In degrees, to the right above 0. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetSteerAngle() const { return Shown.SteerAngle; }
	/** In newton meters. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetDriveTorque() const { return Shown.MotorTorque / 10000; }
	/** How hard it's braked, in newton meters. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetBrakeTorque() const { return Shown.BrakeTorque / 10000; }
	/** Whether it stands on something. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	bool IsGrounded() const { return Shown.bGrounded; }
	/** How much it slides the way it rolls: above 0 where it turns faster than the ground goes by. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetForwardSlip() const { return Shown.ForwardSlip; }
	/** How much it slides across the way it rolls. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetSidewaysSlip() const { return Shown.SidewaysSlip; }
	/** How hard it presses on the ground, in newtons. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetGroundForce() const { return Shown.Force / 100; }
	/** Where it stands. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	FVector GetGroundPoint() const { return FVector(Shown.Point); }
	/** The way the ground faces where it stands. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	FVector GetGroundNormal() const { return FVector(Shown.Normal); }
	/** The way it rolls along the ground. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	FVector GetGroundForwardVector() const { return FVector(Shown.Forward); }
	/** The way to its right along the ground. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	FVector GetGroundRightVector() const { return FVector(FVector3f::CrossProduct(Shown.Normal, Shown.Forward)); }
	/** The simulated Actor it stands on. Nothing in the air, and on scenery. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	ASimulatedActor* GetGroundActor() const;
	/** Turns a minute. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetRPM() const { return Shown.Spin * 9.549296f; }
	/** In radians a second. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetWheelAngularVelocity() const { return Shown.Spin; }
	/** How far above where it rests it is, in centimeters: below 0 where it hangs lower. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetSuspensionOffset() const { return Shown.Compression; }
	/** How much of its body it holds up, in kilograms. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel")
	float GetSprungMass() const { return Shown.SprungMass; }

	/** In centimeters. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetWheelRadius() const { return Shown.Radius / Shown.Scale; }
	/** In kilograms: what it takes to spin it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetWheelMass() const { return Shown.Mass; }
	/** How its spin dies down by itself. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetWheelDampingRate() const { return Shown.DampingRate / 10000; }
	/** Whether it finds ground and holds its body up. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	bool IsWheelEnabled() const { return Shown.bEnabled; }
	/** How far it goes up from where it rests, in centimeters. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetSuspensionMaxRaise() const { return Shown.Raise() / Shown.Scale; }
	/** How far it goes down from where it rests, in centimeters. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetSuspensionMaxDrop() const { return Shown.Drop() / Shown.Scale; }
	/** How stiff its spring is, in newtons a meter. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetSpringRate() const { return Shown.Spring; }
	/** How its spring stops bouncing, in newtons for a meter a second. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetSuspensionDamping() const { return Shown.Damper; }
	/** How far above the bottom of the wheel the body is pushed by it, in centimeters. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	float GetSuspensionForceHeight() const { return Shown.ForceHeight / Shown.Scale; }
	/** Whether it falls away from its body no faster than its spring and its weight take it. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	bool IsSuspensionExpansionLimited() const { return Shown.bExpansionLimited; }
	/** How its tire holds the way it rolls. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	FPurrWheelFriction GetForwardFriction() const { return Shown.ForwardFriction; }
	/** How its tire holds across the way it rolls. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	FPurrWheelFriction GetSidewaysFriction() const { return Shown.SidewaysFriction; }
	/** Where it rests, from its Actor's own place. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	FVector GetRestLocation() const;
	/** Whether it stands on what is of a channel. */
	UFUNCTION(BlueprintPure, Category = "Cheetah|Wheel|Settings")
	bool BlocksChannel(ECollisionChannel Channel) const { return (Shown.Mask & int64(1) << int32(Channel)) != 0; }

	// Simulated code's

	/** In degrees, to the right above 0. It stays so until the next call, as the torques do. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel")
	void SetSteerAngle(float Degrees) { Purr::OnlySimulated(TEXT("SetSteerAngle")); }
	/** In newton meters, forward above 0. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel")
	void SetDriveTorque(float NewtonMeters) { Purr::OnlySimulated(TEXT("SetDriveTorque")); }
	/** In newton meters, against the way it turns. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel")
	void SetBrakeTorque(float NewtonMeters) { Purr::OnlySimulated(TEXT("SetBrakeTorque")); }
	/** In radians a second. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel")
	void SetWheelAngularVelocity(float RadiansPerSecond) { Purr::OnlySimulated(TEXT("SetWheelAngularVelocity")); }
	/** How much of its body it holds up, in kilograms, where that isn't its share of the weight. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel")
	void SetSprungMass(float Kilograms) { Purr::OnlySimulated(TEXT("SetSprungMass")); }
	/** Has all the body's wheels share its weight again, by where they are. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel")
	void ResetSprungMasses() { Purr::OnlySimulated(TEXT("ResetSprungMasses")); }
	/**
	 * How many small steps a tick takes all the body's wheels in: StepsBelow while it goes slower than SpeedThreshold, in
	 * centimeters a second, and StepsAbove above it. More for a stiff spring or a light wheel.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel")
	void ConfigureVehicleSubsteps(float SpeedThreshold, int32 StepsBelow, int32 StepsAbove) { Purr::OnlySimulated(TEXT("ConfigureVehicleSubsteps")); }

	/** In centimeters. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetWheelRadius(float Centimeters) { Purr::OnlySimulated(TEXT("SetWheelRadius")); }
	/** In kilograms: what it takes to spin it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetWheelMass(float Kilograms) { Purr::OnlySimulated(TEXT("SetWheelMass")); }
	/** How its spin dies down by itself. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetWheelDampingRate(float InRate) { Purr::OnlySimulated(TEXT("SetWheelDampingRate")); }
	/** Off, it finds no ground and holds nothing up. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetWheelEnabled(bool bEnabled) { Purr::OnlySimulated(TEXT("SetWheelEnabled")); }
	/** Where it rests stays where it is. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetSuspensionMaxRaise(float Centimeters) { Purr::OnlySimulated(TEXT("SetSuspensionMaxRaise")); }
	/** How far it goes down from where it rests, in centimeters. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetSuspensionMaxDrop(float Centimeters) { Purr::OnlySimulated(TEXT("SetSuspensionMaxDrop")); }
	/** How stiff its spring is, in newtons a meter. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetSpringRate(float NewtonsPerMeter) { Purr::OnlySimulated(TEXT("SetSpringRate")); }
	/** How its spring stops bouncing, in newtons for a meter a second. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetSuspensionDamping(float InDamping) { Purr::OnlySimulated(TEXT("SetSuspensionDamping")); }
	/**
	 * How far above the bottom of the wheel the body is pushed by it, in centimeters. Higher, and a car leans less in a
	 * turn.
	 */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetSuspensionForceHeight(float Centimeters) { Purr::OnlySimulated(TEXT("SetSuspensionForceHeight")); }
	/** Whether it falls away from its body no faster than its spring and its weight take it. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetSuspensionExpansionLimited(bool bLimited) { Purr::OnlySimulated(TEXT("SetSuspensionExpansionLimited")); }
	/** How its tire holds the way it rolls: how a motor and a brake hold. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetForwardFriction(const FPurrWheelFriction& Friction) { Purr::OnlySimulated(TEXT("SetForwardFriction")); }
	/** How its tire holds across the way it rolls: how it holds in a turn. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetSidewaysFriction(const FPurrWheelFriction& Friction) { Purr::OnlySimulated(TEXT("SetSidewaysFriction")); }
	/** Where it rests, from its Actor's own place. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetRestLocation(FVector Location) { Purr::OnlySimulated(TEXT("SetRestLocation")); }
	/** ECR_Block, and it stands on what is of the channel, or ECR_Ignore. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetCollisionResponseToChannel(ECollisionChannel Channel, ECollisionResponse NewResponse) { Purr::OnlySimulated(TEXT("SetCollisionResponseToChannel")); }
	/** ECR_Block, and it stands on everything, or ECR_Ignore, and on nothing. */
	UFUNCTION(BlueprintCallable, Category = "Cheetah|Wheel|Settings")
	void SetCollisionResponseToAllChannels(ECollisionResponse NewResponse) { Purr::OnlySimulated(TEXT("SetCollisionResponseToAllChannels")); }

	/** As its settings and its place on its Actor make it. */
	Purr::FWheelState Made() const;

protected:
	virtual void OnRegister() override;
	virtual void BeginPlay() override;

private:
	friend class FPurrMirror;
	friend void Purr::PackActor(Purr::FArgument& To, const UPurrWheelComponent* Wheel);
	void Show();                            // On its Actor, as Shown has it
	uint64 Birth = 0, Lineage = 0;          // Its own entity
	Purr::FWheelState Shown;
	FVector At = FVector::ZeroVector;       // On its Actor, where it was last put
	FQuat Turned = FQuat::Identity;
	bool bPut = false;
};
