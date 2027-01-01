// Details in Play: a Purr Body's and a Purr Wheel's settings as the match has them, one that's
// changed there put in the match, and which of an Actor's fields a person can change

#include "Algo/Find.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "NavLinkComponent.h"
#include "NavLinkCustomComponent.h"
#include "NavRelevantComponent.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrMirror.h"
#include "PurrWheel.h"
#include "Simulated.h"

namespace
{
	const TCHAR* const NotLocked = TEXT("the match was built with nothing of this body locked. Tick a lock in its Details before you press Play");
	const TCHAR* const NotLimited = TEXT("the match was built with no body that has a Max Angular Velocity of its own. Tick this one's before you press Play");
	const TCHAR* const NotCentered = TEXT("the match was built with this body's weight where its shapes put it. Set its Center Of Mass Offset before you press Play");

	struct FSetting // Of a Purr Body, and the match's that FPurrBodies makes of it
	{
		const TCHAR* Name;
		const char* Component;
		const char* Field;
		const TCHAR* Without; // Why it can't be changed where the match has no such component
	};
	const FSetting Settings[] = {
		{ TEXT("Mass"), "Box3D.Body", "mass", nullptr },
		{ TEXT("GravityScale"), "Box3D.Body", "gravityScale", nullptr },
		{ TEXT("LinearDamping"), "Box3D.Body", "linearDamping", nullptr },
		{ TEXT("AngularDamping"), "Box3D.Body", "angularDamping", nullptr },
		{ TEXT("bUseCCD"), "Box3D.Body", "bullet", nullptr },
		{ TEXT("bRewind"), "Box3D.Body", "rewind", nullptr },
		{ TEXT("CenterOfMassOffset"), "UnrealCentered", "by", NotCentered },
		{ TEXT("bLockXTranslation"), "Box3D.BodySettings", "lockPositionX", NotLocked },
		{ TEXT("bLockYTranslation"), "Box3D.BodySettings", "lockPositionY", NotLocked },
		{ TEXT("bLockZTranslation"), "Box3D.BodySettings", "lockPositionZ", NotLocked },
		{ TEXT("bLockXRotation"), "Box3D.BodySettings", "lockRotationX", NotLocked },
		{ TEXT("bLockYRotation"), "Box3D.BodySettings", "lockRotationY", NotLocked },
		{ TEXT("bLockZRotation"), "Box3D.BodySettings", "lockRotationZ", NotLocked },
	};
	const char* const OwnLimit = "maxAngularVelocity"; // Of a Box3D.Body, in radians a second: the project's where negative
	enum : int32 { Static, Kinematic, Dynamic }; // Box3D.BodyType

	template <typename T>
	TConstArrayView<uint8> BytesOf(const T& Value)
	{
		return MakeArrayView(reinterpret_cast<const uint8*>(&Value), sizeof Value);
	}
}

bool FPurrMirror::GiveBody(const UPurrBodyComponent& Body, const FPurrEntity& Entity, const FProperty& Property, FGive To, FString& Why)
{
	const FString Name = Property.GetName();
	const uint32 Row = Api->find(Match, Entity.Birth, Entity.Lineage);
	purr_unreal_field Field = {};
	if (Name == TEXT("Type"))
	{
		const uint32 Type = Api->type(Match, "Box3D.Body");
		int32 Is = Static;
		if (!Api->read(Match, Row, "Box3D.Body", "type", &Is, sizeof Is) || !Api->field(Match, Type, "type", &Field))
		{
			return false;
		}
		const int32 Wanted = Body.Type == EPurrBodyType::Dynamic ? Dynamic : Kinematic;
		if (Is == Static)
		{
			Why = TEXT("its shape is a mesh's triangles, and a body of those stands still");
			return false;
		}
		if (Wanted == Dynamic && Body.GetOwner()->FindComponentByClass<UPurrCharacterMovement>())
		{
			Why = TEXT("its Purr Character Movement moves it, which only a Kinematic one can be");
			return false;
		}
		return Took(To(Type, Field.offset, Entity, BytesOf(Wanted)), Why);
	}
	if (Name == TEXT("MaxAngularVelocity") || Name == TEXT("bOverrideMaxAngularVelocity"))
	{
		const float Limit = Body.bOverrideMaxAngularVelocity ? FMath::DegreesToRadians(FMath::Abs(Body.MaxAngularVelocity)) : -1;
		if (!Api->field(Match, Api->type(Match, "Box3D.Body"), OwnLimit, &Field))
		{
			Why = NotLimited;
			return false;
		}
		return Took(To(Api->type(Match, "Box3D.Body"), Field.offset, Entity, BytesOf(Limit)), Why);
	}
	const FSetting* Setting = Algo::FindByPredicate(Settings, [&Name](const FSetting& One) { return Name == One.Name; });
	const uint32 Type = Setting ? Api->type(Match, Setting->Component) : PURR_UNREAL_NONE;
	if (!Setting)
	{
		return false;
	}
	if (Type == PURR_UNREAL_NONE || !Api->has(Match, Row, Setting->Component) || !Api->field(Match, Type, Setting->Field, &Field))
	{
		Why = Setting->Without ? FString(Setting->Without) : FString();
		return false;
	}
	TArray<uint8> Value;
	TArray<TArray<uint8>> Entries;
	Value.SetNumZeroed(Field.size);
	if (!Write(&Property, Property.ContainerPtrToValuePtr<void>(&Body), Value.GetData(), Field.size, 0, Entries) || !Took(To(Type, Field.offset, Entity, Value), Why))
	{
		return false;
	}
	const bool bSet = false; // Its center is worked out again
	return Setting->Without != NotCentered || !Api->field(Match, Type, "set", &Field) || To(Type, Field.offset, Entity, BytesOf(bSet));
}

bool FPurrMirror::GiveWheel(UPurrWheelComponent& Wheel, const FProperty& Property, FGive To, FString& Why)
{
	const FPurrEntity Entity = { Wheel.Birth, Wheel.Lineage };
	const Purr::FWheelState Typed = Wheel.Made(), &Was = Wheel.Shown;
	Purr::FWheelState Next = Was;
	const FString Name = Property.GetName();
	// Where it rests stays where it is, as SetSuspensionMaxRaise keeps it
	const auto Travels = [&](float Up, float Down)
	{
		Next.Center.Z += Up - Was.Raise();
		Next.SuspensionDistance = Up + Down;
		Next.TargetPosition = Up + Down > 0 ? Down / (Up + Down) : 0.5f;
	};
	if (Name == TEXT("WheelRadius")) Next.Radius = Typed.Radius;
	else if (Name == TEXT("WheelMass")) Next.Mass = Typed.Mass;
	else if (Name == TEXT("WheelDampingRate")) Next.DampingRate = Typed.DampingRate;
	else if (Name == TEXT("bWheelEnabled")) Next.bEnabled = Typed.bEnabled;
	else if (Name == TEXT("SuspensionMaxRaise")) Travels(FMath::Max(Wheel.SuspensionMaxRaise, 0.0f) * Was.Scale, Was.Drop());
	else if (Name == TEXT("SuspensionMaxDrop")) Travels(Was.Raise(), FMath::Max(Wheel.SuspensionMaxDrop, 0.0f) * Was.Scale);
	else if (Name == TEXT("SpringRate")) Next.Spring = Typed.Spring;
	else if (Name == TEXT("SuspensionDamping")) Next.Damper = Typed.Damper;
	else if (Name == TEXT("SuspensionForceHeight")) Next.ForceHeight = Typed.ForceHeight;
	else if (Name == TEXT("bSuspensionExpansionLimited")) Next.bExpansionLimited = Typed.bExpansionLimited;
	else if (Name == TEXT("ForwardFriction")) Next.ForwardFriction = Typed.ForwardFriction;
	else if (Name == TEXT("SidewaysFriction")) Next.SidewaysFriction = Typed.SidewaysFriction;
	else if (Name == TEXT("WheelTraceCollisionResponses")) Next.Mask = Typed.Mask;
	else return false;
	const uint8 *From = reinterpret_cast<const uint8*>(&Next), *Old = reinterpret_cast<const uint8*>(&Was);
	for (const FWheelStep& Step : WheelSteps)
	{
		if (FMemory::Memcmp(From + Step.To, Old + Step.To, Step.Size) && !Took(To(WheelType, Step.From, Entity, MakeArrayView(From + Step.To, Step.Size)), Why))
		{
			return false;
		}
	}
	Wheel.Shown = Next; // Another of its settings may be changed before the match's next frame
	return true;
}

#if WITH_EDITOR

void FPurrMirror::ShowSettings(const purr_unreal_api& InApi, purr_unreal_match* InMatch, UActorComponent& Of)
{
	const ASimulatedActor* Actor = Cast<ASimulatedActor>(Of.GetOwner());
	if (!Actor || Find({ Actor->Birth, Actor->Lineage }) != Actor)
	{
		return;
	}
	if (UPurrWheelComponent* Wheel = Cast<UPurrWheelComponent>(&Of); Wheel && Wheel->Birth)
	{
		Wheel->WheelRadius = Wheel->GetWheelRadius();
		Wheel->WheelMass = Wheel->GetWheelMass();
		Wheel->WheelDampingRate = Wheel->GetWheelDampingRate();
		Wheel->bWheelEnabled = Wheel->IsWheelEnabled();
		Wheel->SuspensionMaxRaise = Wheel->GetSuspensionMaxRaise();
		Wheel->SuspensionMaxDrop = Wheel->GetSuspensionMaxDrop();
		Wheel->SpringRate = Wheel->GetSpringRate();
		Wheel->SuspensionDamping = Wheel->GetSuspensionDamping();
		Wheel->SuspensionForceHeight = Wheel->GetSuspensionForceHeight();
		Wheel->bSuspensionExpansionLimited = Wheel->IsSuspensionExpansionLimited();
		Wheel->ForwardFriction = Wheel->GetForwardFriction();
		Wheel->SidewaysFriction = Wheel->GetSidewaysFriction();
		for (int32 Channel = 0; Channel < 32; Channel++)
		{
			const ECollisionChannel One = ECollisionChannel(Channel);
			if ((Wheel->WheelTraceCollisionResponses.GetResponse(One) == ECR_Block) != Wheel->BlocksChannel(One))
			{
				Wheel->WheelTraceCollisionResponses.SetResponse(One, Wheel->BlocksChannel(One) ? ECR_Block : ECR_Ignore);
			}
		}
	}
	UPurrBodyComponent* Body = Cast<UPurrBodyComponent>(&Of);
	const uint32 Row = Body ? InApi.find(InMatch, Actor->Birth, Actor->Lineage) : PURR_UNREAL_NONE;
	if (Row == PURR_UNREAL_NONE)
	{
		return;
	}
	const TGuardValue<const purr_unreal_api*> Asks(Api, &InApi);
	const TGuardValue<purr_unreal_match*> Reads(Match, InMatch);
	for (const FSetting& Setting : Settings)
	{
		const FProperty* Property = Body->GetClass()->FindPropertyByName(Setting.Name);
		const uint32 Type = Api->type(Match, Setting.Component);
		purr_unreal_field Field = {};
		TArray<uint8> Value;
		if (Type != PURR_UNREAL_NONE && Api->field(Match, Type, Setting.Field, &Field))
		{
			Value.SetNumZeroed(Field.size);
		}
		if (Value.Num() && Api->read(Match, Row, Setting.Component, Setting.Field, Value.GetData(), Field.size))
		{
			Copy(Property, Property->ContainerPtrToValuePtr<void>(Body), Value.GetData(), Field.size, 0);
		}
		else if (Setting.Without)
		{
			Property->ClearValue_InContainer(Body); // No lock, and no offset
		}
	}
	float Limit = -1;
	Body->bOverrideMaxAngularVelocity = Api->read(Match, Row, "Box3D.Body", OwnLimit, &Limit, sizeof Limit) && Limit >= 0;
	if (Body->bOverrideMaxAngularVelocity)
	{
		Body->MaxAngularVelocity = FMath::RadiansToDegrees(Limit);
	}
	int32 Type = Static;
	if (Api->read(Match, Row, "Box3D.Body", "type", &Type, sizeof Type) && Type != Static)
	{
		Body->Type = Type == Dynamic ? EPurrBodyType::Dynamic : EPurrBodyType::Kinematic;
	}
	FVector3f Goes = FVector3f::ZeroVector, Turns = FVector3f::ZeroVector;
	uint8 bAsleep = 0;
	Body->bInPlay = Api->read(Match, Row, "Box3D.Body", "velocity", &Goes, sizeof Goes) && Api->read(Match, Row, "Box3D.Body", "angularVelocity", &Turns, sizeof Turns)
		&& Api->read(Match, Row, "Box3D.Body", "asleep", &bAsleep, sizeof bAsleep);
	if (Body->bInPlay)
	{
		Body->LinearVelocity = FVector(Goes);
		Body->AngularVelocity = FMath::RadiansToDegrees(FVector(Turns));
		Body->bAsleep = bAsleep != 0;
	}
}

// What wouldn't reach the match is greyed. What's this machine's own is as Unreal has it
bool FPurrMirror::CanEdit(const UObject& Of, const FProperty& Property, bool bChanges) const
{
	const UActorComponent* Part = Cast<UActorComponent>(&Of);
	const ASimulatedActor* Actor = Cast<ASimulatedActor>(Part ? Part->GetOwner() : &Of);
	if (!Actor || Find({ Actor->Birth, Actor->Lineage }) != Actor)
	{
		return true;
	}
	const FName Name = Property.GetFName();
	const UClass* Owner = Property.GetOwnerClass();
	if (Owner == UPurrBodyComponent::StaticClass() || Owner == UPurrWheelComponent::StaticClass())
	{
		return bChanges;
	}
	if (Owner == UPhysicsConstraintComponent::StaticClass())
	{
		return false;
	}
	static const FName Cuts[] = { TEXT("bDynamicObstacle"), TEXT("AreaClassOverride"), TEXT("bUseSystemDefaultObstacleAreaClass"), TEXT("bCanEverAffectNavigation") };
	if (Part && bObstacles && (Owner->IsChildOf(UNavRelevantComponent::StaticClass()) || MakeArrayView(Cuts).Contains(Name)))
	{
		return false; // ...and these
	}
	if (Part && bLinks && (Owner->IsChildOf(UNavLinkCustomComponent::StaticClass()) || Owner == UNavLinkComponent::StaticClass()))
	{
		return false;
	}
	static const FName Shapes[] = { TEXT("BoxExtent"), TEXT("SphereRadius"), TEXT("CapsuleRadius"), TEXT("CapsuleHalfHeight"), TEXT("BodyInstance") };
	if (Part && Part->IsA<UPrimitiveComponent>() && MakeArrayView(Shapes).Contains(Name))
	{
		return false; // The match took these as it was built
	}
	if (Part && Part == Actor->GetRootComponent() && (Name == USceneComponent::GetRelativeLocationPropertyName() || Name == USceneComponent::GetRelativeRotationPropertyName()
		|| Name == USceneComponent::GetRelativeScale3DPropertyName()))
	{
		return bChanges;
	}
	const FClass* Class = Classes.FindByPredicate([Owner](const FClass& One) { return One.Class == (Owner == AActor::StaticClass() ? ASimulatedActor::StaticClass() : Owner); });
	const bool bHas = Class && (Class->Steps.ContainsByPredicate([&Property](const FStep& One) { return One.Property == &Property; })
		|| (Class->Tags.Num() && Name == GET_MEMBER_NAME_CHECKED(AActor, Tags)));
	return bChanges || !bHas;
}

#endif
