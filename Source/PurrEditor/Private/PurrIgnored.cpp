#include "PurrIgnored.h"

#include "AnimGraphNode_BlendSpacePlayer.h"
#include "AnimGraphNode_LayeredBoneBlend.h"
#include "AnimGraphNode_SequencePlayer.h"
#include "AnimGraphNode_StateResult.h"
#include "AnimStateTransitionNode.h"
#include "Animation/AnimSequenceBase.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Interfaces/IProjectManager.h"
#include "LandscapeHeightfieldCollisionComponent.h"
#include "LandscapeLayerInfoObject.h"
#include "LandscapeProxy.h"
#include "Misc/PackageName.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicsEngine/BodySetup.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "ProjectDescriptor.h"
#include "PurrBody.h"
#include "PurrSaid.h"
#include "Simulated.h"

namespace
{
	using FSet = FPurrIgnored::FSet;
	using EIs = FSet::EIs;

	struct FRow
	{
		const TCHAR* Path;
		const TCHAR* Name = nullptr; // As Details has it, where that isn't its own
		const TCHAR* Twin = nullptr; // The Purr Body's that is this in the match
	};

	// What Unreal's physics moves a body by, which a Purr Body has a setting of its own for...
	const FRow OnBody[] = {
		{ TEXT("BodyInstance.MassInKgOverride"), nullptr, TEXT("Mass") },
		{ TEXT("BodyInstance.MassScale"), nullptr, TEXT("Mass") },
		{ TEXT("BodyInstance.LinearDamping"), nullptr, TEXT("LinearDamping") },
		{ TEXT("BodyInstance.AngularDamping"), nullptr, TEXT("AngularDamping") },
		{ TEXT("BodyInstance.bEnableGravity"), nullptr, TEXT("GravityScale") },
		{ TEXT("BodyInstance.COMNudge"), nullptr, TEXT("CenterOfMassOffset") },
		{ TEXT("BodyInstance.MaxAngularVelocity"), nullptr, TEXT("bOverrideMaxAngularVelocity") },
		{ TEXT("BodyInstance.bStartAwake"), nullptr, TEXT("bStartAwake") },
		{ TEXT("BodyInstance.bUseCCD"), TEXT("CCD"), TEXT("bUseCCD") },
		{ TEXT("BodyInstance.bLockXTranslation"), TEXT("Lock Position X"), TEXT("bLockXTranslation") },
		{ TEXT("BodyInstance.bLockYTranslation"), TEXT("Lock Position Y"), TEXT("bLockYTranslation") },
		{ TEXT("BodyInstance.bLockZTranslation"), TEXT("Lock Position Z"), TEXT("bLockZTranslation") },
		{ TEXT("BodyInstance.bLockXRotation"), TEXT("Lock Rotation X"), TEXT("bLockXRotation") },
		{ TEXT("BodyInstance.bLockYRotation"), TEXT("Lock Rotation Y"), TEXT("bLockYRotation") },
		{ TEXT("BodyInstance.bLockZRotation"), TEXT("Lock Rotation Z"), TEXT("bLockZRotation") },
		{ TEXT("BodyInstance.DOFMode"), TEXT("Constraints > Mode"), TEXT("Plane") },
		// ...and what it has none for
		{ TEXT("BodyInstance.InertiaTensorScale") },
		{ TEXT("BodyInstance.MaxDepenetrationVelocity") },
		{ TEXT("BodyInstance.SleepFamily") },
		{ TEXT("BodyInstance.CustomSleepThresholdMultiplier") },
		{ TEXT("BodyInstance.StabilizationThresholdMultiplier") },
		{ TEXT("BodyInstance.GravityGroupIndex") },
		{ TEXT("BodyInstance.bOverrideSolverAsyncDeltaTime") },
		{ TEXT("BodyInstance.bUseMACD") },
		{ TEXT("BodyInstance.bGyroscopicTorqueEnabled") },
		{ TEXT("BodyInstance.bInertiaConditioning") },
		{ TEXT("BodyInstance.bOneWayInteraction") },
		{ TEXT("BodyInstance.bAllowPartialIslandSleep") },
		{ TEXT("bIgnoreRadialForce") },
		{ TEXT("bIgnoreRadialImpulse") },
	};
	const FRow OnSpawn[] = { { TEXT("SpawnCollisionHandlingMethod") } };
	const FRow OnPart[] = { { TEXT("BodyInstance.bAutoWeld") } };
	const FRow OnShape[] = {
		{ TEXT("BodyInstance.bSmoothEdgeCollisions") },
		{ TEXT("BodyInstance.bIgnoreAnalyticCollisions") },
		{ TEXT("bTraceComplexOnMove") },
	};
	const FRow OnGround[] = {
		{ TEXT("CanCharacterStepUpOn") },
		{ TEXT("BodyInstance.WalkableSlopeOverride.WalkableSlopeBehavior") },
		{ TEXT("BodyInstance.WalkableSlopeOverride.WalkableSlopeAngle") },
	};
	const FRow OnMesh[] = {
		{ TEXT("WalkableSlopeOverride.WalkableSlopeBehavior") },
		{ TEXT("WalkableSlopeOverride.WalkableSlopeAngle") },
	};
	const FRow OnTriangles[] = { { TEXT("bDoubleSidedGeometry") } };
	const FRow OnMaterial[] = { { TEXT("SoftCollisionMode") }, { TEXT("SoftCollisionThickness") }, { TEXT("BaseFrictionImpulse") } };
	const FRow OnFalling[] = { { TEXT("SleepLinearVelocityThreshold") }, { TEXT("SleepAngularVelocityThreshold") }, { TEXT("SleepCounterThreshold") } };
	const FRow OnWeight[] = { { TEXT("RaiseMassToPower") } };
	const FRow OnJoint[] = {
		{ TEXT("ConstraintInstance.ProfileInstance.ContactTransferScale") },
		{ TEXT("ConstraintInstance.ProfileInstance.bParentDominates") },
		{ TEXT("ConstraintInstance.ProfileInstance.bEnableProjection") },
		{ TEXT("ConstraintInstance.ProfileInstance.ProjectionLinearAlpha") },
		{ TEXT("ConstraintInstance.ProfileInstance.ProjectionAngularAlpha") },
		{ TEXT("ConstraintInstance.ProfileInstance.ProjectionLinearTolerance") },
		{ TEXT("ConstraintInstance.ProfileInstance.ProjectionAngularTolerance") },
		{ TEXT("ConstraintInstance.ProfileInstance.bEnableShockPropagation") },
		{ TEXT("ConstraintInstance.ProfileInstance.ShockPropagationAlpha") },
		{ TEXT("ConstraintInstance.ProfileInstance.bEnableMassConditioning") },
		{ TEXT("ConstraintInstance.ProfileInstance.bUseLinearJointSolver") },
	};
	const FRow OnTurned[] = { { TEXT("ConstraintInstance.ProfileInstance.AngularDrive.LimitViolationResponse") } };
	const FRow OnPlastic[] = { { TEXT("ConstraintInstance.ProfileInstance.bLinearPlasticity"), TEXT("Linear Plasticity") }, { TEXT("ConstraintInstance.ProfileInstance.bAngularPlasticity"), TEXT("Angular Plasticity") } };
	const FRow OnLinear[] = { { TEXT("ConstraintInstance.ProfileInstance.LinearLimit.Restitution"), TEXT("Linear Limits > Restitution") }, { TEXT("ConstraintInstance.ProfileInstance.LinearLimit.ContactDistance"), TEXT("Linear Limits > Contact Distance") } };
	const FRow OnCone[] = { { TEXT("ConstraintInstance.ProfileInstance.ConeLimit.Restitution"), TEXT("Swing Limits > Restitution") }, { TEXT("ConstraintInstance.ProfileInstance.ConeLimit.ContactDistance"), TEXT("Swing Limits > Contact Distance") } };
	const FRow OnTwist[] = { { TEXT("ConstraintInstance.ProfileInstance.TwistLimit.Restitution"), TEXT("Twist Limits > Restitution") }, { TEXT("ConstraintInstance.ProfileInstance.TwistLimit.ContactDistance"), TEXT("Twist Limits > Contact Distance") } };
	const FRow OnLayer[] = { { TEXT("PhysMaterial") } };
	const FRow OnLandscape[] = { { TEXT("SimpleCollisionMipLevel") } };
	const FRow OnSkin[] = { { TEXT("bEnablePerPolyCollision") } };
	const FRow OnAnimated[] = { { TEXT("bPauseAnims") }, { TEXT("bEnableAnimation") }, { TEXT("bNoSkeletonUpdate") } };
	const FRow OnHeard[] = { { TEXT("bSuppressNotifyEventDispatch") } };
	const FRow OnBones[] = { { TEXT("KinematicBonesUpdateType") } };
	const FRow OnNotify[] = { { TEXT("Notifies.NotifyTriggerChance") }, { TEXT("Notifies.NotifyFilterType") }, { TEXT("Notifies.bTriggerOnDedicatedServer") } };
	const FRow OnNode[] = { { TEXT("InitialUpdateFunction") }, { TEXT("BecomeRelevantFunction") }, { TEXT("UpdateFunction") } };
	const FRow OnState[] = { { TEXT("StateEntryFunction") }, { TEXT("StateFullyBlendedInFunction") }, { TEXT("StateExitFunction") }, { TEXT("StateFullyBlendedOutFunction") } };
	const FRow OnGrouped[] = { { TEXT("Node.bOverridePositionWhenJoiningSyncGroupAsLeader") } };
	const FRow OnLayered[] = { { TEXT("Node.bMeshSpaceScaleBlend") } };
	const FRow OnMoving[] = { { TEXT("Node.bBlendRootMotionBasedOnRootBone") } };
	const FRow OnTransition[] = { { TEXT("SyncGroupNameToRequireValidMarkersRule") }, { TEXT("bOnlyEvaluateWhenActive") } };

	// A setting by its path: what has it, and where that is in an object and in the one it's compared with
	struct FPlace
	{
		const FProperty* Its = nullptr;
		const UStruct* In = nullptr;
		const void* Here = nullptr;
		const void* There = nullptr;
	};

	// Null for one this Unreal hasn't got
	FPlace Find(const UStruct* In, const TCHAR* Path, const void* Here, const void* There)
	{
		TArray<FString> Names;
		FString(Path).ParseIntoArray(Names, TEXT("."));
		for (int32 i = 0; In; i++)
		{
			const FProperty* const Its = In->FindPropertyByName(*Names[i]);
			if (!Its || i == Names.Num() - 1)
			{
				return { Its, In, Here, There };
			}
			const FStructProperty* const Struct = CastField<FStructProperty>(Its);
			In = Struct ? Struct->Struct : nullptr;
			Here = Here ? Its->ContainerPtrToValuePtr<void>(Here) : nullptr;
			There = There ? Its->ContainerPtrToValuePtr<void>(There) : nullptr;
		}
		return {};
	}

	FString Shown(const FProperty* Its, const void* Container)
	{
		const FNumericProperty* const Number = CastField<FNumericProperty>(Its);
		const FEnumProperty* const Enum = CastField<FEnumProperty>(Its);
		const void* const At = Its->ContainerPtrToValuePtr<void>(Container);
		if (const UEnum* const Of = Enum ? Enum->GetEnum() : Number ? Number->GetIntPropertyEnum() : nullptr)
		{
			return Of->GetDisplayNameTextByValue((Enum ? Enum->GetUnderlyingProperty() : Number)->GetSignedIntPropertyValue(At)).ToString();
		}
		if (Number)
		{
			return Number->IsFloatingPoint() ? FString::Printf(TEXT("%.6g"), Number->GetFloatingPointPropertyValue(At)) : Number->GetNumericPropertyValueToString(At);
		}
		const FStructProperty* const Struct = CastField<FStructProperty>(Its);
		if (Struct && Struct->Struct == TBaseStructure<FVector>::Get())
		{
			const FVector& Is = *static_cast<const FVector*>(At);
			return FString::Printf(TEXT("%.6g, %.6g, %.6g"), Is.X, Is.Y, Is.Z);
		}
		return FString();
	}

	// Whether its EditCondition holds, so that Details has it to set: names, `!`, `==` and `&&`. bTicked: it has a tick box
	// of its own, which is on
	bool IsThere(const FPlace& Is, const void* Container, bool& bTicked)
	{
		TArray<FString> Parts;
		Is.Its->GetMetaData(TEXT("EditCondition")).ParseIntoArray(Parts, TEXT("&&"));
		for (FString Name : Parts)
		{
			FString Value = TEXT("True");
			if (Name.Split(TEXT("=="), &Name, &Value))
			{
				Value.Split(TEXT("::"), nullptr, &Value, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
			}
			Name.TrimStartAndEndInline();
			if (Name.RemoveFromStart(TEXT("!")))
			{
				Value = TEXT("False");
			}
			const FProperty* const By = Is.In->FindPropertyByName(*Name);
			if (!By)
			{
				continue;
			}
			FString Has;
			By->ExportText_InContainer(0, Has, Container, Container, nullptr, PPF_None);
			if (Has != Value.TrimStartAndEnd())
			{
				return false;
			}
			bTicked |= By->HasMetaData(TEXT("InlineEditConditionToggle"));
		}
		return true;
	}

	// As Unreal or a plugin makes it, whatever the project's own Blueprint or C++ class of it says
	const UObject* DefaultOf(const UObject& Of)
	{
		const FProjectDescriptor* const Project = IProjectManager::Get().GetCurrentProject();
		const auto IsOwn = [Project](const UClass* Class)
		{
			const FString Name = FPackageName::GetShortName(Class->GetPackage());
			return !Class->HasAnyClassFlags(CLASS_Native) || (Project && Project->Modules.ContainsByPredicate([&Name](const FModuleDescriptor& One) { return One.Name == *Name; }));
		};
		const UClass* Class = Of.GetClass();
		while (IsOwn(Class))
		{
			Class = Class->GetSuperClass();
		}
		return Class->GetDefaultObject();
	}

	// Of `Rows`, those that aren't as Unreal has them. bOfClass: whether its class has every one of them
	void Changed(const UObject& Of, TConstArrayView<FRow> Rows, TArray<FSet>& Out, bool& bOfClass, TFunctionRef<bool(const FRow&, FSet&)> Takes)
	{
		const UObject* const Default = DefaultOf(Of);
		for (const FRow& Row : Rows)
		{
			const FPlace Is = Find(Of.GetClass(), Row.Path, &Of, Default);
			bool bTicked = false;
			if (!Is.Its || !IsThere(Is, Is.Here, bTicked) || (!bTicked && Is.Its->Identical_InContainer(Is.Here, Is.There)))
			{
				continue;
			}
			FSet One;
			One.Name = Row.Name ? FString(Row.Name) : Is.Its->GetDisplayNameText().ToString();
			if (const FBoolProperty* const Bool = CastField<FBoolProperty>(Is.Its))
			{
				One.Is = Bool->GetPropertyValue_InContainer(Is.Here) ? EIs::On : EIs::Off;
			}
			else if (bTicked)
			{
				One.Fix = TEXT("Untick {0}.");
			}
			else
			{
				One.Back = Shown(Is.Its, Is.There);
			}
			if (!Takes(Row, One))
			{
				continue;
			}
			Out.Add(MoveTemp(One));
			const FPlace Class = Find(Of.GetClass(), Row.Path, &Of, Of.GetArchetype());
			bool bClassTicked = false;
			bOfClass &= Class.Its->Identical_InContainer(Class.Here, Class.There) && IsThere(Is, Class.There, bClassTicked) && bTicked == bClassTicked;
		}
	}

	bool Every(const FRow&, FSet&)
	{
		return true;
	}

	// ...a name or a function of a node's, which has none as Unreal makes it
	bool Cleared(const FRow&, FSet& One)
	{
		One.Fix = One.Is == EIs::Set ? TEXT("Clear {0}.") : TEXT("");
		return true;
	}

	// One of a plugin's or of Unreal's own is no one's here to change
	bool IsTheirs(const UObject& Of)
	{
		return Of.GetPackage()->GetName().StartsWith(TEXT("/Engine/"));
	}

	FString AllOf(const TArray<FString>& Names)
	{
		return Names.Num() == 1 ? Names[0] : FString::Join(MakeArrayView(Names).LeftChop(1), TEXT(", ")) + TEXT(" and ") + Names.Last();
	}

	// "Inertia Tensor Scale set, which does nothing in the match. Set it back to 1, 1, 1."
	FString Said(const TArray<FSet>& Sets)
	{
		TArray<FString> By[3], Parts, Fixed;
		for (const FSet& One : Sets)
		{
			By[int32(One.Is)].Add(One.Name);
		}
		const TCHAR* const Hows[] = { TEXT(" on"), TEXT(" off"), TEXT(" set") };
		for (int32 i = 0; i < 3; i++)
		{
			if (By[i].Num())
			{
				Parts.Add(AllOf(By[i]) + Hows[i]);
			}
		}
		const bool bOne = Sets.Num() == 1;
		FString Fix;
		for (const FSet& One : Sets)
		{
			Fix = Fix.IsEmpty() ? One.Fix : Fix;
			if (!Fix.IsEmpty() && One.Fix == Fix)
			{
				Fixed.Add(One.Name);
			}
		}
		if (Fixed.Num())
		{
			Fix = Fix.Replace(TEXT("{0}"), Fixed.Num() < Sets.Num() ? *AllOf(Fixed) : bOne ? TEXT("it") : TEXT("them"));
		}
		else if (By[0].Num() == Sets.Num() || By[1].Num() == Sets.Num())
		{
			Fix = FString::Printf(TEXT("Turn %s %s."), bOne ? TEXT("it") : TEXT("them"), By[0].Num() ? TEXT("off") : TEXT("on"));
		}
		else
		{
			Fix = bOne && !Sets[0].Back.IsEmpty() ? FString::Printf(TEXT("Set it back to %s."), *Sets[0].Back) : bOne ? FString(TEXT("Set it back to Unreal's default.")) : FString(TEXT("Set them back to Unreal's defaults."));
		}
		return FString::Printf(TEXT("%s, which %s nothing in the match. %s"), *AllOf(Parts), bOne ? TEXT("does") : TEXT("do"), *Fix);
	}
}

FString FPurrIgnored::NameOf(const UActorComponent& Of, bool bOfClass)
{
	const AActor* const Actor = Of.GetOwner();
	const bool bClass = bOfClass && Of.CreationMethod != EComponentCreationMethod::Instance; // (One added in the level is the Actor's own)
	FString Name = bClass ? Actor->GetClass()->GetName() : Actor->GetActorNameOrLabel();
	if (bClass)
	{
		Name.RemoveFromEnd(TEXT("_C"));
	}
	return Name + TEXT("'s ") + Of.GetName();
}

void FPurrIgnored::OfShape(const UPrimitiveComponent& Of, const UPurrBodyComponent* Body, bool bWalks, bool bScenery, bool bSample, TArray<FOne>& Out)
{
	const FBodyInstance& Is = Of.BodyInstance;
	const AActor* const Actor = Of.GetOwner();
	TArray<FSet> Sets;
	bool bOfClass = true;
	if (Is.bSimulatePhysics && !Body && !bWalks && (bScenery || Actor->IsA<ASimulatedActor>())) // (Of another that a simulated one points at, Plain says it)
	{
		// (Its weight and the rest are what Make Simulated gives a Purr Body, and are nothing by themselves)
		FSet& Falls = Sets.AddDefaulted_GetRef();
		Falls.Name = TEXT("Simulate Physics");
		Falls.Is = EIs::On;
		Falls.Fix = bScenery ? FString::Printf(TEXT("Right-click %s and pick Make Simulated."), *Actor->GetActorNameOrLabel()) : FString(TEXT("Add a Purr Body instead."));
		bOfClass = !bScenery && CastChecked<UPrimitiveComponent>(Of.GetArchetype())->BodyInstance.bSimulatePhysics;
	}
	else if (!bScenery && Body && Body->Type == EPurrBodyType::Dynamic && !bWalks)
	{
		const USceneComponent* On = Of.GetAttachParent();
		while (On && !Cast<UPrimitiveComponent>(On))
		{
			On = On->GetAttachParent();
		}
		if (On) // In Unreal too it's of the body that it's on, which goes by its own
		{
			Changed(Of, OnPart, Sets, bOfClass, Every);
		}
		else
		{
			if (Is.bSimulatePhysics)
			{
				FSet& Falls = Sets.AddDefaulted_GetRef();
				Falls.Name = TEXT("Simulate Physics");
				Falls.Is = EIs::On;
				Falls.Fix = TEXT("Turn {0} off.");
				bOfClass = CastChecked<UPrimitiveComponent>(Of.GetArchetype())->BodyInstance.bSimulatePhysics;
			}
			Changed(Of, OnBody, Sets, bOfClass, [&](const FRow& Row, FSet& One)
			{
				// What its Purr Body says already, as Make Simulated leaves the two, is no one's to say again
				const FProperty* const Twin = Row.Twin ? Body->GetClass()->FindPropertyByName(Row.Twin) : nullptr;
				One.Fix = Twin ? FString(TEXT("Set {0} on its Purr Body instead.")) : One.Fix;
				return !Twin || Twin->Identical_InContainer(Body, GetDefault<UPurrBodyComponent>());
			});
		}
	}
	Changed(Of, OnShape, Sets, bOfClass, Every);
	if (Of.IsA<USkeletalMeshComponent>())
	{
		Changed(Of, OnSkin, Sets, bOfClass, Every);
	}
	Changed(Of, OnGround, Sets, bOfClass, [](const FRow&, FSet& One) { return One.bWalked = true; });
	if (Sets.Num())
	{
		Out.Add({ NameOf(Of, bSample || bOfClass), MoveTemp(Sets) });
	}
	const ECollisionEnabled::Type Works = Of.GetCollisionEnabled();
	if (Works == ECollisionEnabled::ProbeOnly || Works == ECollisionEnabled::QueryAndProbe)
	{
		const bool bAll = CastChecked<UPrimitiveComponent>(Of.GetArchetype())->BodyInstance.GetCollisionEnabled(false) == Works;
		Out.Add({ NameOf(Of, bSample || bAll), {}, FString::Printf(TEXT("%s as its Collision Enabled, and the match has no probes. Set it to Query Only."), Works == ECollisionEnabled::ProbeOnly ? TEXT("Probe Only") : TEXT("Query and Probe")) });
	}
}

void FPurrIgnored::OfMaterial(const UPhysicalMaterial* Of, bool bFalls, bool bWeighs, TArray<FOne>& Out)
{
	if (!Of || IsTheirs(*Of))
	{
		return;
	}
	TArray<FSet> Sets;
	bool bOfClass = true;
	Changed(*Of, OnMaterial, Sets, bOfClass, Every);
	if (Of->StaticFriction > Of->Friction) // Up to that it changes nothing in Unreal either
	{
		FSet& One = Sets.AddDefaulted_GetRef();
		One.Name = TEXT("Static Friction");
		One.Back = TEXT("0");
	}
	if (bFalls)
	{
		Changed(*Of, OnFalling, Sets, bOfClass, Every);
	}
	if (bWeighs)
	{
		Changed(*Of, OnWeight, Sets, bOfClass, [](const FRow&, FSet& One) { One.Fix = TEXT("Set the Mass of its Purr Body instead."); return true; });
	}
	if (Sets.Num())
	{
		Out.Add({ Of->GetName(), MoveTemp(Sets) });
	}
}

void FPurrIgnored::OfMesh(const UBodySetup* Of, bool bTriangles, TArray<FOne>& Out)
{
	if (!Of || IsTheirs(*Of) || !Of->GetOuter() || !Of->GetOuter()->IsAsset())
	{
		return;
	}
	TArray<FSet> Sets;
	bool bOfClass = true;
	Changed(*Of, OnMesh, Sets, bOfClass, [](const FRow&, FSet& One) { return One.bWalked = true; });
	if (bTriangles)
	{
		Changed(*Of, OnTriangles, Sets, bOfClass, Every);
	}
	if (Sets.Num())
	{
		Out.Add({ Of->GetOuter()->GetName(), MoveTemp(Sets) });
	}
}

void FPurrIgnored::OfGround(const ULandscapeHeightfieldCollisionComponent& Of, TArray<FOne>& Out)
{
	const TCHAR* const Fix = TEXT("Set the Landscape's Default Phys Material instead.");
	const ALandscapeProxy* const Proxy = Of.GetLandscapeProxy();
	const FString Who = Proxy ? Proxy->GetActorNameOrLabel() : Of.GetName();
	if (Of.SimpleCollisionSizeQuads > 0) // It's above the Collision Mip Level, here or for this component alone
	{
		Out.Add({ Who, { { TEXT("Simple Collision Mip Level"), FSet::EIs::Set, TEXT("0") } } });
	}
	for (const ULandscapeLayerInfoObject* Layer : Of.ComponentLayerInfos)
	{
		TArray<FSet> Sets;
		bool bOfClass = true;
		if (Layer && !IsTheirs(*Layer))
		{
			Changed(*Layer, OnLayer, Sets, bOfClass, [Fix](const FRow&, FSet& One) { One.Fix = Fix; return true; });
		}
		if (Sets.Num())
		{
			Out.Add({ Layer->GetName(), MoveTemp(Sets) });
		}
	}
	if (Of.PhysicalMaterialRenderObjects.Num())
	{
		Out.Add({ Who + TEXT("'s material"), {}, FString::Printf(TEXT("a Landscape Physical Material Output, which does nothing in the match. %s"), Fix) });
	}
}

void FPurrIgnored::OfConstraint(const UPhysicsConstraintComponent& Of, bool bSample, TArray<FOne>& Out)
{
	const FConstraintInstance& Is = Of.ConstraintInstance;
	TArray<FSet> Sets;
	bool bOfClass = true;
	if (Is.GetLinearXMotion() == LCM_Limited || Is.GetLinearYMotion() == LCM_Limited || Is.GetLinearZMotion() == LCM_Limited)
	{
		Changed(Of, OnLinear, Sets, bOfClass, Every);
	}
	if (Is.GetAngularSwing1Motion() == ACM_Limited || Is.GetAngularSwing2Motion() == ACM_Limited)
	{
		Changed(Of, OnCone, Sets, bOfClass, Every);
	}
	if (Is.GetAngularTwistMotion() == ACM_Limited)
	{
		Changed(Of, OnTwist, Sets, bOfClass, Every);
	}
	if (Is.IsAngularOrientationDriveEnabled() && (Is.GetAngularSwing1Motion() == ACM_Limited || Is.GetAngularSwing2Motion() == ACM_Limited || Is.GetAngularTwistMotion() == ACM_Limited))
	{
		Changed(Of, OnTurned, Sets, bOfClass, Every);
	}
	Changed(Of, OnPlastic, Sets, bOfClass, Every);
	Changed(Of, OnJoint, Sets, bOfClass, Every);
	if (Sets.Num())
	{
		Out.Add({ NameOf(Of, bSample || bOfClass), MoveTemp(Sets) });
	}
}

void FPurrIgnored::OfClass(const UClass& Of, TArray<FOne>& Out)
{
	TArray<FSet> Sets;
	bool bOfClass = true;
	Changed(*Of.GetDefaultObject(), OnSpawn, Sets, bOfClass, Every);
	if (Sets.Num())
	{
		FString Name = Of.GetName();
		Name.RemoveFromEnd(TEXT("_C"));
		Out.Add({ Name, MoveTemp(Sets) });
	}
}

void FPurrIgnored::OfAnimated(const USkeletalMeshComponent& Of, bool bHears, TArray<FOne>& Out)
{
	TArray<FSet> Sets;
	bool bOfClass = true;
	Changed(Of, OnAnimated, Sets, bOfClass, Every);
	if (bHears)
	{
		Changed(Of, OnHeard, Sets, bOfClass, Every);
	}
	if (Of.GetPhysicsAsset() && Of.GetCollisionEnabled() != ECollisionEnabled::NoCollision)
	{
		Changed(Of, OnBones, Sets, bOfClass, Every);
	}
	if (Sets.Num())
	{
		Out.Add({ NameOf(Of, bOfClass), MoveTemp(Sets) });
	}
}

void FPurrIgnored::OfNotify(const FAnimNotifyEvent& Of, const FString& Who, TArray<FOne>& Out)
{
	TArray<FSet> Sets;
	if (Of.NotifyTriggerChance < 1)
	{
		Sets.Add({ TEXT("Notify Trigger Chance"), EIs::Set, TEXT("1") });
	}
	if (Of.NotifyFilterType != ENotifyFilterType::NoFiltering)
	{
		Sets.Add({ TEXT("Notify Filter Type"), EIs::Set, TEXT("No Filtering") });
	}
	if (!Of.bTriggerOnDedicatedServer)
	{
		Sets.Add({ TEXT("Trigger on Dedicated Server"), EIs::Off });
	}
	if (Sets.Num())
	{
		Out.Add({ Who, MoveTemp(Sets) });
	}
}

FString FPurrIgnored::OfNode(const UEdGraphNode& Of, bool bMovesRoot)
{
	TArray<FSet> Sets;
	bool bOfClass = true;
	if (Of.IsA<UAnimStateTransitionNode>())
	{
		Changed(Of, OnTransition, Sets, bOfClass, Cleared);
		return Sets.Num() ? Said(Sets) : FString();
	}
	Changed(Of, OnNode, Sets, bOfClass, Cleared);
	if (Of.IsA<UAnimGraphNode_StateResult>())
	{
		Changed(Of, OnState, Sets, bOfClass, Cleared);
	}
	const UAnimGraphNode_SequencePlayer* const Sequence = Cast<UAnimGraphNode_SequencePlayer>(&Of);
	const UAnimGraphNode_BlendSpacePlayer* const Space = Cast<UAnimGraphNode_BlendSpacePlayer>(&Of);
	const FAnimNode_AssetPlayerBase* const Player = Sequence ? static_cast<const FAnimNode_AssetPlayerBase*>(&Sequence->Node) : Space ? &Space->Node : nullptr;
	if (Player && Player->GetGroupMethod() == EAnimSyncMethod::SyncGroup && !Player->GetGroupName().IsNone())
	{
		Changed(Of, OnGrouped, Sets, bOfClass, Every);
	}
	if (Of.IsA<UAnimGraphNode_LayeredBoneBlend>())
	{
		Changed(Of, OnLayered, Sets, bOfClass, Every);
		if (bMovesRoot)
		{
			Changed(Of, OnMoving, Sets, bOfClass, Every);
		}
	}
	return Sets.Num() ? Said(Sets) : FString();
}

void FPurrIgnored::Say(const TArray<FOne>& All, bool bWalked, TArray<FPurrSaid>& Out)
{
	TArray<FOne> Each; // What's of one thing is one warning, whoever found it
	for (const FOne& One : All)
	{
		FOne* const Known = One.Sets.Num() ? Each.FindByPredicate([&One](const FOne& Has) { return Has.Who == One.Who && Has.Sets.Num(); }) : nullptr;
		if (!Known)
		{
			Each.Add(One);
			continue;
		}
		for (const FSet& Set : One.Sets)
		{
			if (!Known->Sets.ContainsByPredicate([&Set](const FSet& Has) { return Has.Name == Set.Name; }))
			{
				Known->Sets.Add(Set);
			}
		}
	}
	TMap<FString, TArray<FString>> Who; // By what they have, in the order that it came
	for (const FOne& One : Each)
	{
		const TArray<FSet> Sets = One.Sets.FilterByPredicate([bWalked](const FSet& Set) { return bWalked || !Set.bWalked; });
		if (Sets.Num() || !One.Has.IsEmpty())
		{
			Who.FindOrAdd(Sets.Num() ? Said(Sets) : One.Has).AddUnique(One.Who);
		}
	}
	for (const TPair<FString, TArray<FString>>& One : Who)
	{
		const int32 More = One.Value.Num() - 1;
		Out.Emplace(One.Value[0] + (More ? FString::Printf(TEXT(" and %d more have "), More) : FString(TEXT(" has "))) + One.Key, false);
	}
}

TArray<FString> FPurrIgnored::All()
{
	TArray<FString> Out;
	const auto Add = [&Out](const UClass* Of, TConstArrayView<FRow> Rows)
	{
		for (const FRow& Row : Rows)
		{
			Out.Add(Of->GetName() + TEXT(".") + Row.Path);
		}
	};
	for (const TConstArrayView<FRow> Rows : { MakeConstArrayView(OnBody), MakeConstArrayView(OnPart), MakeConstArrayView(OnShape), MakeConstArrayView(OnGround) })
	{
		Add(UPrimitiveComponent::StaticClass(), Rows);
	}
	Add(AActor::StaticClass(), OnSpawn);
	Add(UBodySetup::StaticClass(), OnMesh);
	Add(UBodySetup::StaticClass(), OnTriangles);
	for (const TConstArrayView<FRow> Rows : { MakeConstArrayView(OnMaterial), MakeConstArrayView(OnFalling), MakeConstArrayView(OnWeight) })
	{
		Add(UPhysicalMaterial::StaticClass(), Rows);
	}
	for (const TConstArrayView<FRow> Rows : { MakeConstArrayView(OnJoint), MakeConstArrayView(OnTurned), MakeConstArrayView(OnPlastic), MakeConstArrayView(OnLinear), MakeConstArrayView(OnCone), MakeConstArrayView(OnTwist) })
	{
		Add(UPhysicsConstraintComponent::StaticClass(), Rows);
	}
	for (const TConstArrayView<FRow> Rows : { MakeConstArrayView(OnSkin), MakeConstArrayView(OnAnimated), MakeConstArrayView(OnHeard), MakeConstArrayView(OnBones) })
	{
		Add(USkeletalMeshComponent::StaticClass(), Rows);
	}
	Add(ULandscapeLayerInfoObject::StaticClass(), OnLayer);
	Add(ALandscapeProxy::StaticClass(), OnLandscape);
	Add(UAnimSequenceBase::StaticClass(), OnNotify);
	Add(UAnimGraphNode_Base::StaticClass(), OnNode);
	Add(UAnimGraphNode_StateResult::StaticClass(), OnState);
	Add(UAnimGraphNode_SequencePlayer::StaticClass(), OnGrouped);
	Add(UAnimGraphNode_BlendSpacePlayer::StaticClass(), OnGrouped);
	Add(UAnimGraphNode_LayeredBoneBlend::StaticClass(), OnLayered);
	Add(UAnimGraphNode_LayeredBoneBlend::StaticClass(), OnMoving);
	Add(UAnimStateTransitionNode::StaticClass(), OnTransition);
	return Out;
}
