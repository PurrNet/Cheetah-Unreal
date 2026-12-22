#include "PurrWheel.h"

#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Hash/CityHash.h"
#include "PurrMatch.h"
#include "PurrModule.h"

uint64 Purr::WheelKey(const UPurrWheelComponent& Wheel)
{
	const FTCHARToUTF8 Name(*Wheel.GetName());
	return CityHash64(Name.Get(), uint32(Name.Length())) >> 1; // Purr's long has a sign
}

UPurrWheelComponent::UPurrWheelComponent()
{
	SidewaysFriction.ExtremumSlip = 0.2f;
	SidewaysFriction.AsymptoteSlip = 0.5f;
	SidewaysFriction.AsymptoteValue = 0.75f;
	WheelTraceCollisionResponses = FCollisionResponseContainer::GetDefaultResponseContainer();
}

Purr::FWheelState UPurrWheelComponent::Made() const
{
	Purr::FWheelState Is;
	const AActor* Car = Super::GetOwner();
	const FTransform Place = GetComponentTransform();
	// The match's place of an Actor has no scale: its shapes are as large as its scale makes them, and so is this
	const FTransform In = Car ? FTransform(Car->GetActorQuat(), Car->GetActorLocation()) : Place;
	const float By = float(FMath::Abs(Place.GetScale3D().Z));
	Is.Scale = By > 0 ? By : 1;
	Is.Size = Car ? FVector3f(Car->GetActorScale3D()) : FVector3f::OneVector;
	Is.Turn = FQuat4f(In.GetRotation().Inverse() * Place.GetRotation());
	Is.Radius = FMath::Max(WheelRadius, 0.0f) * Is.Scale;
	Is.Mass = FMath::Max(WheelMass, 0.00001f);
	Is.DampingRate = FMath::Max(WheelDampingRate, 0.001f) * 10000;
	const float Up = FMath::Max(SuspensionMaxRaise, 0.0f) * Is.Scale, Down = FMath::Max(SuspensionMaxDrop, 0.0f) * Is.Scale;
	Is.SuspensionDistance = Up + Down;
	Is.TargetPosition = Up + Down > 0 ? Down / (Up + Down) : 0.5f;
	Is.Center = FVector3f(In.InverseTransformPositionNoScale(Place.GetLocation())) + FVector3f(0, 0, Up);
	Is.ForceHeight = SuspensionForceHeight * Is.Scale;
	Is.Spring = FMath::Max(SpringRate, 0.0f);
	Is.Damper = FMath::Max(SuspensionDamping, 0.0f);
	Is.ForwardFriction = ForwardFriction;
	Is.SidewaysFriction = SidewaysFriction;
	Is.bEnabled = bWheelEnabled;
	Is.bExpansionLimited = bSuspensionExpansionLimited;
	for (int32 Channel = 0; Channel < 32; Channel++)
	{
		Is.Mask |= WheelTraceCollisionResponses.GetResponse(ECollisionChannel(Channel)) == ECR_Block ? int64(1) << Channel : 0;
	}
	return Is;
}

void UPurrWheelComponent::OnRegister()
{
	Super::OnRegister();
	if (!Birth) // Until the match shows it
	{
		Shown = Made();
	}
}

void UPurrWheelComponent::BeginPlay()
{
	Super::BeginPlay();
	const ASimulatedActor* Car = GetOwner();
	if (!Car)
	{
		UE_LOG(LogPurr, Error, TEXT("%s is on %s, which isn't a simulated Actor, so the match doesn't have it. Make the Actor's class derive from ASimulatedActor, in a Blueprint by Reparent Blueprint."),
			*GetName(), *GetNameSafe(Super::GetOwner()));
	}
	else if (Car->Birth && !Birth)
	{
		UE_LOG(LogPurr, Error, TEXT("The match doesn't have %s's wheel %s: it has those the Actor's class or its level gives it, and one that Unreal's own code adds is on this machine alone. Add it to the class, and turn it on in simulated code: SetWheelEnabled(true)."),
			*Car->GetActorNameOrLabel(), *GetName());
	}
}

ASimulatedActor* UPurrWheelComponent::GetGroundActor() const
{
	const UWorld* World = GetWorld();
	const UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	const UPurrMatch* Match = Game ? Game->GetSubsystem<UPurrMatch>() : nullptr;
	return Match && Shown.bGrounded ? Match->GetActorWith({ Shown.Ground[0], Shown.Ground[1] }) : nullptr;
}

FVector UPurrWheelComponent::GetRestLocation() const
{
	const auto Over = [](float Value, float By) { return By == 0 ? double(Value) : double(Value / By); };
	return FVector(Over(Shown.Center.X, Shown.Size.X), Over(Shown.Center.Y, Shown.Size.Y), Over(Shown.Center.Z - Shown.Raise(), Shown.Size.Z));
}

// As Box3D.WheelPose has it: up its suspension from where that's at the top, then steered about the Actor's Z and rolled
// about the wheel's Y, forward above 0. After its Actor was put in its place
void UPurrWheelComponent::Show(const Purr::FWheelState& Is)
{
	Shown = Is;
	const AActor* Car = Super::GetOwner();
	const FVector Now = FVector(Is.Center) + FVector(0, 0, Is.Compression - Is.Raise());
	const FQuat Turns = FQuat(FVector(0, 0, 1), FMath::DegreesToRadians(double(Is.SteerAngle))) * FQuat(FVector(0, 1, 0), double(Is.Turned)) * FQuat(Is.Turn);
	const USceneComponent* Root = Car ? Car->GetRootComponent() : nullptr;
	if (!Root || Root == this || (bPut && Now == At && Turns == Turned && GetAttachParent() == Root))
	{
		return; // Its Actor took it along
	}
	At = Now;
	Turned = Turns;
	bPut = true;
	const FQuat Frame = Car->GetActorQuat();
	SetWorldLocationAndRotation(Car->GetActorLocation() + Frame.RotateVector(Now), Frame * Turns, false, nullptr, ETeleportType::TeleportPhysics);
}
