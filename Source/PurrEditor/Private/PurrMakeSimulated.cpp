// Unreal's Simulate Physics made the match's, as Unity's Make Bodies Simulated does it there

#include "PurrMakeSimulated.h"

#include "ActorFactories/ActorFactoryBlueprint.h"
#include "AssetRegistry/AssetData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/Selection.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrBody.h"
#include "PurrModule.h"
#include "ScopedTransaction.h"
#include "Simulated.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "ToolMenus.h"

#define LOCTEXT_NAMESPACE "PurrMakeSimulated"

namespace
{
	/** What Unreal's physics moves an Actor by, or null: its root where that simulates, else the first that does. */
	UPrimitiveComponent* Moved(const AActor* Actor)
	{
		if (!Actor || Actor->FindComponentByClass<UPurrBodyComponent>())
		{
			return nullptr;
		}
		const auto Falls = [](const UPrimitiveComponent* One) { return One && One->BodyInstance.bSimulatePhysics && !One->IsA<USkeletalMeshComponent>() && !One->IsEditorOnly(); };
		if (UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Actor->GetRootComponent()); Falls(Root))
		{
			return Root;
		}
		TInlineComponentArray<UPrimitiveComponent*> All(Actor);
		UPrimitiveComponent* const* First = All.FindByPredicate(Falls);
		return First ? *First : nullptr;
	}

	void Under(AActor* Actor, TArray<AActor*>& Out)
	{
		if (Actor && !Out.Contains(Actor))
		{
			Out.Add(Actor);
			Actor->ForEachAttachedActors([&Out](AActor* One) { Under(One, Out); return true; });
		}
	}

	AActor* End(const UPhysicsConstraintComponent* Joint, bool bSecond)
	{
		const FName Part = (bSecond ? Joint->ComponentName2 : Joint->ComponentName1).ComponentName;
		AActor* Named = bSecond ? Joint->ConstraintActor2 : Joint->ConstraintActor1;
		return Named ? Named : Part.IsNone() ? nullptr : Joint->GetOwner();
	}

	/** Those of them that Unreal's physics moves, and what the level's Physics Constraints tie to those: a rig is made whole. */
	TArray<AActor*> Rig(const TArray<AActor*>& Actors)
	{
		TArray<AActor*> All, Out;
		for (AActor* Actor : Actors)
		{
			Under(Actor, All);
		}
		for (AActor* Actor : All)
		{
			if (Moved(Actor))
			{
				Out.Add(Actor);
			}
			TInlineComponentArray<UPhysicsConstraintComponent*> Joints(Actor);
			for (const UPhysicsConstraintComponent* Joint : Joints)
			{
				for (AActor* Tied : { End(Joint, false), End(Joint, true) })
				{
					if (Moved(Tied)) Out.AddUnique(Tied);
				}
			}
		}
		if (Out.IsEmpty())
		{
			return Out;
		}
		TArray<TPair<AActor*, AActor*>> Ties;
		for (TActorIterator<AActor> Actor(Out[0]->GetWorld()); Actor; ++Actor)
		{
			TInlineComponentArray<UPhysicsConstraintComponent*> Joints(*Actor);
			for (const UPhysicsConstraintComponent* Joint : Joints)
			{
				Ties.Emplace(End(Joint, false), End(Joint, true));
			}
		}
		for (int32 Had = 0; Had != Out.Num();)
		{
			Had = Out.Num();
			for (const TPair<AActor*, AActor*>& Tie : Ties)
			{
				if (Out.Contains(Tie.Key) && Moved(Tie.Value)) Out.AddUnique(Tie.Value);
				if (Out.Contains(Tie.Value) && Moved(Tie.Key)) Out.AddUnique(Tie.Key);
			}
		}
		return Out;
	}

	/** A body's values from Unreal's to the match's. `Turned`: how it stands in its Actor, whose body it's now. */
	void Copy(UPrimitiveComponent* From, UPurrBodyComponent* To, const FQuat& Turned, const FString& Whose)
	{
		const FBodyInstance& Is = From->BodyInstance;
		To->Mass = Is.bOverrideMass ? Is.GetMassOverride() : FMath::IsNearlyEqual(Is.MassScale, 1.0f) ? 0 : From->CalculateMass();
		To->GravityScale = Is.bEnableGravity ? 1 : 0;
		To->LinearDamping = Is.LinearDamping;
		To->AngularDamping = Is.AngularDamping;
		To->bOverrideMaxAngularVelocity = Is.bOverrideMaxAngularVelocity;
		if (Is.bOverrideMaxAngularVelocity)
		{
			To->MaxAngularVelocity = Is.MaxAngularVelocity;
		}
		To->bUseCCD = Is.bUseCCD;
		To->bStartAwake = Is.bStartAwake;
		const EDOFMode::Type Mode = FBodyInstance::ResolveDOFMode(Is.DOFMode);
		const int32 Across = Mode == EDOFMode::YZPlane ? 0 : Mode == EDOFMode::XZPlane ? 1 : Mode == EDOFMode::XYPlane ? 2 : INDEX_NONE;
		// One that never chose stays the project's, which Plane is as it begins. Any other is held by its locks alone
		const bool bProjects = Is.DOFMode == EDOFMode::Default && (Across == INDEX_NONE || (Is.bLockTranslation && Is.bLockRotation));
		if (!bProjects)
		{
			To->Plane = EPurrPlane::None;
		}
		if (Mode == EDOFMode::SixDOF)
		{
			To->bLockXTranslation = Is.bLockXTranslation;
			To->bLockYTranslation = Is.bLockYTranslation;
			To->bLockZTranslation = Is.bLockZTranslation;
			To->bLockXRotation = Is.bLockXRotation;
			To->bLockYRotation = Is.bLockYRotation;
			To->bLockZRotation = Is.bLockZRotation;
		}
		else if (Across != INDEX_NONE && !bProjects) // In a plane: it doesn't leave it, and turns about what stands on it
		{
			To->bLockXTranslation = Is.bLockTranslation && Across == 0;
			To->bLockYTranslation = Is.bLockTranslation && Across == 1;
			To->bLockZTranslation = Is.bLockTranslation && Across == 2;
			To->bLockXRotation = Is.bLockRotation && Across != 0;
			To->bLockYRotation = Is.bLockRotation && Across != 1;
			To->bLockZRotation = Is.bLockRotation && Across != 2;
		}
		else if (Mode == EDOFMode::CustomPlane)
		{
			UE_LOG(LogPurr, Warning, TEXT("%s was held in a plane of its own (Constraints > Mode), which the match doesn't have. Lock axes in its Purr Body instead."), *Whose);
		}
		To->CenterOfMassOffset = Turned.RotateVector(Is.COMNudge);
		if (!Is.InertiaTensorScale.Equals(FVector::OneVector))
		{
			UE_LOG(LogPurr, Warning, TEXT("%s had an Inertia Tensor Scale, which the match doesn't have: how hard it is to turn is worked out from its collision. Change the collision to adjust it."), *Whose);
		}
	}

	void Stop(UPrimitiveComponent* Of)
	{
		Of->Modify();
		if (Of->IsRegistered())
		{
			Of->SetSimulatePhysics(false);
		}
		Of->BodyInstance.bSimulatePhysics = false;
	}

	/** An Actor of the match's as the level has it, by itself. */
	void MakeOne(AActor* Actor, UPrimitiveComponent* Falls)
	{
		Actor->Modify();
		UPurrBodyComponent* Body = NewObject<UPurrBodyComponent>(Actor, MakeUniqueObjectName(Actor, UPurrBodyComponent::StaticClass(), TEXT("PurrBody")), RF_Transactional);
		Copy(Falls, Body, Actor->GetActorQuat().Inverse() * Falls->GetComponentQuat(), Actor->GetActorNameOrLabel());
		Actor->AddInstanceComponent(Body);
		Body->RegisterComponent();
		Stop(Falls);
		Actor->PostEditChange();
	}

	/** The component of a Blueprint's own that physics moves its Actors by, or null where the level alone says so. */
	UPrimitiveComponent* Template(const UBlueprint* Blueprint, FName Part)
	{
		USCS_Node* Node = Blueprint && Blueprint->SimpleConstructionScript ? Blueprint->SimpleConstructionScript->FindSCSNode(Part) : nullptr;
		UPrimitiveComponent* Its = Node ? Cast<UPrimitiveComponent>(Node->ComponentTemplate) : nullptr;
		return Its && Its->BodyInstance.bSimulatePhysics ? Its : nullptr;
	}

	/** A Blueprint, for every Actor of it. */
	void MakeAll(UBlueprint* Blueprint, UPrimitiveComponent* Falls)
	{
		Blueprint->Modify();
		USimpleConstructionScript* Parts = Blueprint->SimpleConstructionScript;
		Parts->Modify();
		if (!Blueprint->ParentClass->IsChildOf<ASimulatedActor>())
		{
			Blueprint->ParentClass = ASimulatedActor::StaticClass();
			Parts->ValidateSceneRootNodes();
			FBlueprintEditorUtils::RefreshAllNodes(Blueprint);
		}
		USCS_Node* Node = Parts->CreateNode(UPurrBodyComponent::StaticClass(), TEXT("PurrBody"));
		const bool bRoot = Falls == Parts->GetSceneRootComponentTemplate();
		Copy(Falls, CastChecked<UPurrBodyComponent>(Node->ComponentTemplate), bRoot ? FQuat::Identity : Falls->GetRelativeRotation().Quaternion(), Blueprint->GetName());
		Parts->AddNode(Node);
		// Its Actors have what it has, and would keep it as a change of their own
		TArray<UObject*> Its;
		Falls->GetArchetypeInstances(Its);
		for (UObject* One : Its)
		{
			Stop(CastChecked<UPrimitiveComponent>(One));
		}
		Stop(Falls);
		FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint);
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
	}

	/** What one of Unreal's own Actors is made of. Those alike are of one Blueprint. */
	FString Kind(const AActor* Actor)
	{
		FString Out = Actor->GetClass()->GetPathName();
		for (const UActorComponent* Part : Actor->GetComponents())
		{
			if (!Part || Part->IsVisualizationComponent())
			{
				continue;
			}
			const USceneComponent* Scene = Cast<USceneComponent>(Part);
			const bool bRoot = Scene && Scene == Actor->GetRootComponent();
			Out += FString::Printf(TEXT("\n%s %s"), *Part->GetClass()->GetPathName(), *Part->GetName());
			if (Scene && !bRoot && Scene->GetAttachParent())
			{
				Out += TEXT(" on ") + Scene->GetAttachParent()->GetName();
			}
			for (TFieldIterator<FProperty> Its(Part->GetClass()); Its; ++Its)
			{
				const FName Name = Its->GetFName();
				if (!Its->HasAnyPropertyFlags(CPF_Edit) || Its->HasAnyPropertyFlags(CPF_Transient)
					|| (bRoot && (Name == USceneComponent::GetRelativeLocationPropertyName() || Name == USceneComponent::GetRelativeRotationPropertyName() || Name == USceneComponent::GetRelativeScale3DPropertyName())))
				{
					continue;
				}
				for (int32 k = 0; k < Its->ArrayDim; k++)
				{
					if (!Its->Identical_InContainer(Part, Part->GetArchetype(), k))
					{
						Out += FString::Printf(TEXT("\n\t%s %d "), *Name.ToString(), k);
						Its->ExportText_InContainer(k, Out, Part, Part->GetArchetype(), const_cast<UActorComponent*>(Part), PPF_None);
					}
				}
			}
		}
		return Out;
	}

	/** A Blueprint of Simulated Actor that is what an Actor of Unreal's own is, beside the level. */
	UBlueprint* Written(AActor* Like, UPrimitiveComponent* Falls)
	{
		const FString Level = FPackageName::GetLongPackagePath(Like->GetLevel()->GetOutermost()->GetName());
		const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Falls);
		const FString Name = ObjectTools::SanitizeObjectName(TEXT("BP_") + (Mesh && Mesh->GetStaticMesh() ? Mesh->GetStaticMesh()->GetName() : Like->GetActorNameOrLabel()));
		const FString Folder = (Level.IsEmpty() || Level.StartsWith(TEXT("/Temp")) || Level.StartsWith(TEXT("/Engine")) ? FString(TEXT("/Game")) : Level) + TEXT("/Simulated/");
		FString Path = Folder + Name;
		for (int32 k = 2; FindPackage(nullptr, *Path) || FPackageName::DoesPackageExist(Path); k++)
		{
			Path = Folder + Name + FString::FromInt(k);
		}
		const FName Part = Falls->GetFName();
		FKismetEditorUtilities::FHarvestBlueprintFromActorsParams How;
		How.bReplaceActors = false;
		How.bOpenBlueprint = false;
		How.ParentClass = ASimulatedActor::StaticClass();
		UBlueprint* Made = FKismetEditorUtilities::HarvestBlueprintFromActors(Path, { Like }, How);
		if (!Made)
		{
			UE_LOG(LogPurr, Error, TEXT("Can't make the Blueprint %s for %s. Make a Blueprint of Simulated Actor by hand, with the same components and a Purr Body."), *Path, *Like->GetActorNameOrLabel());
			return nullptr;
		}
		// Where the first one stood is no part of what they are
		if (USceneComponent* Root = Made->SimpleConstructionScript->GetSceneRootComponentTemplate())
		{
			Root->SetRelativeLocation_Direct(FVector::ZeroVector);
			Root->SetRelativeRotation_Direct(FRotator::ZeroRotator);
			Root->SetRelativeScale3D_Direct(FVector::OneVector);
		}
		UPrimitiveComponent* Its = Template(Made, Part);
		for (const USCS_Node* Node : Made->SimpleConstructionScript->GetAllNodes())
		{
			UPrimitiveComponent* Other = Its ? nullptr : Cast<UPrimitiveComponent>(Node->ComponentTemplate);
			if (Other && Other->BodyInstance.bSimulatePhysics) Its = Other;
		}
		if (Its)
		{
			MakeAll(Made, Its);
		}
		return Made;
	}
}

bool PurrMakeSimulated::Can(const TArray<AActor*>& Actors)
{
	return !Rig(Actors).IsEmpty();
}

int32 PurrMakeSimulated::Make(const TArray<AActor*>& Actors)
{
	const TArray<AActor*> All = Rig(Actors);
	if (All.IsEmpty())
	{
		return 0;
	}
	int32 Made = 0;
	TArray<AActor*> Ones;                 // Changed where they stand
	TMap<UBlueprint*, FName> Blueprints;  // ...and by their Blueprint, with what physics moves them by
	TMap<FString, TArray<AActor*>> Kinds; // Unreal's own, those alike together
	for (AActor* Actor : All)
	{
		const UPrimitiveComponent* Falls = Moved(Actor);
		TInlineComponentArray<UPrimitiveComponent*> Parts(Actor);
		if (Parts.FilterByPredicate([](const UPrimitiveComponent* One) { return One->BodyInstance.bSimulatePhysics; }).Num() > 1)
		{
			UE_LOG(LogPurr, Warning, TEXT("%s has several components with Simulate Physics, and an Actor is one body in the match: they move as one now. To have them fall apart, make each an Actor of its own."), *Actor->GetActorNameOrLabel());
		}
		UBlueprint* Blueprint = UBlueprint::GetBlueprintFromClass(Actor->GetClass());
		const bool bIn = Actor->IsA<ASimulatedActor>();
		if (Template(Blueprint, Falls->GetFName()) && (bIn || Blueprint->ParentClass == AActor::StaticClass()))
		{
			Blueprints.Add(Blueprint, Falls->GetFName());
		}
		else if (bIn)
		{
			Ones.Add(Actor);
		}
		else if (Actor->GetClass() == AStaticMeshActor::StaticClass() || Actor->GetClass() == AActor::StaticClass())
		{
			Kinds.FindOrAdd(Kind(Actor)).Add(Actor);
		}
		else if (Blueprint)
		{
			UE_LOG(LogPurr, Warning, TEXT("%s stays Unreal's: its Blueprint %s derives from %s. Set its Parent Class to Simulated Actor (Class Settings), and pick Make Simulated again."), *Actor->GetActorNameOrLabel(), *Blueprint->GetName(), *GetNameSafe(Blueprint->ParentClass));
			continue;
		}
		else
		{
			UE_LOG(LogPurr, Warning, TEXT("%s stays Unreal's: %s%s doesn't derive from ASimulatedActor. Derive it from that, and pick Make Simulated again."), *Actor->GetActorNameOrLabel(), Actor->GetClass()->GetPrefixCPP(), *Actor->GetClass()->GetName());
			continue;
		}
		Made++;
	}
	// The new Blueprints are assets, which stay when the step is undone
	TArray<TPair<UBlueprint*, TArray<AActor*>>> News;
	for (const TPair<FString, TArray<AActor*>>& Kind : Kinds)
	{
		if (UBlueprint* Blueprint = Written(Kind.Value[0], Moved(Kind.Value[0])))
		{
			News.Emplace(Blueprint, Kind.Value);
		}
		else
		{
			Made -= Kind.Value.Num();
		}
	}
	const FScopedTransaction Step(LOCTEXT("Step", "Make Simulated"));
	for (AActor* Actor : Ones)
	{
		MakeOne(Actor, Moved(Actor));
	}
	for (const TPair<UBlueprint*, TArray<AActor*>>& Kind : News)
	{
		UBlueprint* Blueprint = Kind.Key;
		TArray<FTransform> Places;
		TArray<TArray<FName>> Tags;
		for (const AActor* Old : Kind.Value)
		{
			Places.Add(Old->GetActorTransform());
			Tags.Add(Old->Tags);
		}
		TArray<AActor*> New;
		UActorFactory* Factory = GEditor->FindActorFactoryByClass(UActorFactoryBlueprint::StaticClass());
		UEditorActorSubsystem::ReplaceActors(Factory, FAssetData(Blueprint), Kind.Value, &New, false);
		for (int32 k = 0; k < New.Num() && New.Num() == Places.Num(); k++)
		{
			New[k]->SetActorTransform(Places[k]);
			New[k]->Tags = Tags[k];
		}
	}
	for (const TPair<UBlueprint*, FName>& Of : Blueprints)
	{
		MakeAll(Of.Key, Template(Of.Key, Of.Value));
	}
	return Made;
}

void PurrMakeSimulated::Menu()
{
	UToolMenus::Get()->ExtendMenu("LevelEditor.ActorContextMenu")->AddDynamicSection("PurrNet", FNewToolMenuDelegate::CreateLambda([](UToolMenu* Menu)
	{
		TArray<AActor*> Selected;
		GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Selected);
		if (GEditor->PlayWorld || !Can(Selected))
		{
			return;
		}
		Menu->AddSection("PurrNet", LOCTEXT("PurrNet", "PurrNet")).AddMenuEntry("MakeSimulated", LOCTEXT("MakeSimulated", "Make Simulated"),
			LOCTEXT("MakeSimulatedTip", "Make its Simulate Physics the match's: the same on every machine, by a Purr Body with the same settings"), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([]
			{
				TArray<AActor*> Of;
				GEditor->GetSelectedActors()->GetSelectedObjects<AActor>(Of);
				if (const int32 Made = Make(Of))
				{
					UE_LOG(LogPurr, Display, TEXT("The match simulates %d more Actors. Undo to go back."), Made);
				}
			})));
	}));
}

#undef LOCTEXT_NAMESPACE
