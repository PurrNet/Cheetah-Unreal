// What the match takes of an Actor, for the Outliner's column and the Details. What it says of
// collision and joints is what the bake says as it takes them: FPurrBodies::Takes and PurrJoints::Takes

#include "PurrHints.h"

#include "ActorTreeItem.h"
#include "Components/PrimitiveComponent.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/MovementComponent.h"
#include "IDetailCustomization.h"
#include "ISceneOutlinerColumn.h"
#include "Modules/ModuleManager.h"
#include "EngineUtils.h"
#include "NavLinkComponent.h"
#include "NavLinkCustomComponent.h"
#include "NavModifierComponent.h"
#include "Navigation/NavLinkProxy.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PropertyEditorModule.h"
#include "PurrAnimator.h"
#include "PurrBodies.h"
#include "PurrBody.h"
#include "PurrCharacterMovement.h"
#include "PurrCuts.h"
#include "PurrEditorSettings.h"
#include "PurrJoints.h"
#include "PurrLinks.h"
#include "PurrMatch.h"
#include "PurrWheel.h"
#include "SceneOutlinerModule.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PurrHints"

namespace
{
	TMap<TWeakObjectPtr<const AActor>, FPurrHint> Worked;
	TMap<TWeakObjectPtr<const UWorld>, bool> Physics; // Whether a level's match has any, so that scenery is in it
	TMap<TWeakObjectPtr<const UWorld>, bool> Matches; // Whether a level has a match, whose agents go over its links
	FDelegateHandle Changed, Listed, Undone;

	const TCHAR* Word(EPurrHint Is)
	{
		return Is == EPurrHint::Simulated ? TEXT("Simulated") : Is == EPurrHint::Unreal ? TEXT("Unreal's") : TEXT("Not taken");
	}

	FLinearColor Color(EPurrHint Is)
	{
		return Is == EPurrHint::Simulated ? FStyleColors::Primary.GetSpecifiedColor() : Is == EPurrHint::Unreal ? FStyleColors::Foreground.GetSpecifiedColor() : FStyleColors::Warning.GetSpecifiedColor();
	}

	bool HasPhysics(UWorld* World)
	{
		if (const bool* Known = Physics.Find(World))
		{
			return *Known;
		}
		return Physics.Add(World, FPurrBodies::Any(World));
	}

	bool HasMatch(const UWorld* World)
	{
		const bool* Known = Matches.Find(World);
		return Known ? *Known : Matches.Add(World, World && TActorIterator<ASimulatedActor>(World));
	}

	FPurrHint Work(const AActor* Actor)
	{
		FPurrHint Out;
		Out.bSimulated = Actor->IsA<ASimulatedActor>();
		const AActor* Top = Actor;
		while (Top && !Top->IsA<ASimulatedActor>())
		{
			Top = Top->GetAttachParentActor();
		}
		const bool bScenery = !Top && !Actor->IsA<APawn>() && !Actor->IsEditorOnly() && HasPhysics(Actor->GetWorld());
		const UPurrBodyComponent* Body = Actor->FindComponentByClass<UPurrBodyComponent>();
		TInlineComponentArray<UActorComponent*> Parts(Actor);
		const bool bLinks = !Actor->IsEditorOnly() && HasMatch(Actor->GetWorld());
		const ANavLinkProxy* Proxy = bLinks ? Cast<ANavLinkProxy>(Actor) : nullptr;
		if (Proxy && Proxy->PointLinks.Num())
		{
			Out.bLinks = true;
			Out.Rows.Add({ nullptr, TEXT("Simple Links"), EPurrHint::Simulated, TEXT("the match's agents go over them") });
		}
		for (const FString& Note : Proxy ? FPurrLinks::Own(*Proxy) : TArray<FString>())
		{
			Out.Rows.Add({ nullptr, GetNameSafe(Proxy->GetClass()->ClassGeneratedBy), EPurrHint::NotTaken, Note });
		}
		for (const UActorComponent* Part : Parts)
		{
			if (Part->IsEditorOnly() || Part->IsVisualizationComponent())
			{
				continue;
			}
			TArray<FString> Notes;
			EPurrHint Is = EPurrHint::Unreal;
			FString Why;
			const UPrimitiveComponent* Shape = Cast<UPrimitiveComponent>(Part);
			if (Part->IsA<USimulatedComponent>() || Part->IsA<UPurrBodyComponent>() || Part->IsA<UPurrWheelComponent>() || Part->IsA<UPurrAnimatorComponent>())
			{
				Is = EPurrHint::Simulated;
				Why = Part->IsA<UPurrBodyComponent>() ? TEXT("the match's physics moves it, by these settings") : Part->IsA<UPurrWheelComponent>() ? TEXT("it holds its Purr Body up in the match")
					: Part->IsA<UPurrAnimatorComponent>() ? TEXT("the match plays its animations") : TEXT("its UPROPERTYs are the match's");
			}
			else if (const UPhysicsConstraintComponent* Joint = Cast<UPhysicsConstraintComponent>(Part))
			{
				if (PurrJoints::Takes(Joint, Notes))
				{
					Is = EPurrHint::Simulated;
					Why = TEXT("a joint of the match's");
				}
			}
			else if (Out.bSimulated && Part->IsA<UNavModifierComponent>())
			{
				Is = EPurrHint::Simulated;
				Why = TEXT("it changes the match's NavMeshes where its Actor's collision is");
			}
			else if (Part->IsA<UNavLinkComponent>() || Part->IsA<UNavLinkCustomComponent>())
			{
				if (bLinks && (!Proxy || Proxy->bSmartLinkIsRelevant))
				{
					Out.bLinks = true;
					Is = EPurrHint::Simulated;
					Why = Part->IsA<UNavLinkComponent>() ? TEXT("the match's agents go over its links") : TEXT("the match's agents go over it, and hear On Smart Link Reached as they come to it");
				}
			}
			else if (Out.bSimulated && Part->IsA<UMovementComponent>())
			{
				Notes.Add(TEXT("it moves this machine's copy alone, which the match puts back. Move the Actor in a simulated graph or a SIMULATE() method, or with a Purr Character Movement"));
			}
			else if (Shape && (Out.bSimulated || bScenery))
			{
				if (FPurrBodies::Takes(Shape, !Out.bSimulated, Notes))
				{
					Is = EPurrHint::Simulated;
					Why = Out.bSimulated ? TEXT("its collision is the match's") : TEXT("scenery: the match's bodies meet it");
				}
				if (Out.bSimulated && Purr::CutsAs(*Shape) == Purr::ECut::Modifier)
				{
					Is = EPurrHint::Simulated;
					Why += Why.IsEmpty() ? TEXT("it's in the way of the match's agents") : TEXT(", and it's in the way of the match's agents");
				}
				if (Shape->BodyInstance.bSimulatePhysics && !Body)
				{
					Notes.Add(Out.bSimulated ? TEXT("Simulate Physics does nothing in the match. Add a Purr Body, which has a mass, gravity and forces there, or right-click the Actor and pick Make Simulated")
						: TEXT("Simulate Physics moves it on this machine alone, and in the match it stands still. Right-click the Actor and pick Make Simulated, or untick Simulate Physics"));
				}
			}
			if (Is == EPurrHint::Simulated || Notes.IsEmpty())
			{
				Out.Rows.Add({ Part, Part->GetName(), Is, Why });
			}
			for (const FString& Note : Notes)
			{
				Out.Rows.Add({ Part, Part->GetName(), EPurrHint::NotTaken, Note });
			}
		}
		return Out;
	}

	void Forget(const UObject* What)
	{
		const UActorComponent* Part = Cast<UActorComponent>(What);
		if (const AActor* Actor = Part ? Part->GetOwner() : Cast<AActor>(What))
		{
			Worked.Remove(Actor);
			Physics.Reset();
			Matches.Reset();
			// A joint says whether what it holds has a body
			for (auto It = Worked.CreateIterator(); It; ++It)
			{
				if (!It.Key().IsValid() || It.Key()->FindComponentByClass<UPhysicsConstraintComponent>()) It.RemoveCurrent();
			}
		}
		else if (What && What->IsAsset()) // A mesh's collision, which any of them may have
		{
			Worked.Reset();
		}
	}

	void ForgetAll()
	{
		Worked.Reset();
		Physics.Reset();
		Matches.Reset();
	}

	/** A dot beside what the match has, with what it takes of it as the tip. Off in the Outliner's header menu, like any column. */
	class FPurrColumn : public ISceneOutlinerColumn
	{
	public:
		FPurrColumn(ISceneOutliner&) {}
		static FName GetID() { return TEXT("PurrNetCheetah"); }
		virtual FName GetColumnID() override { return GetID(); }

		virtual SHeaderRow::FColumn::FArguments ConstructHeaderRowColumn() override
		{
			return SHeaderRow::Column(GetID()).FixedWidth(20.0f).HAlignHeader(HAlign_Center).VAlignHeader(VAlign_Center).DefaultTooltip(LOCTEXT("Column", "What the match has: blue, or orange where it leaves something out"))
			[
				SNew(SImage).Image(FAppStyle::GetBrush("Icons.FilledCircle")).DesiredSizeOverride(FVector2D(8, 8)).ColorAndOpacity(FSlateColor::UseForeground())
			];
		}

		virtual const TSharedRef<SWidget> ConstructRowWidget(FSceneOutlinerTreeItemRef Item, const STableRow<FSceneOutlinerTreeItemPtr>&) override
		{
			const FActorTreeItem* Is = Item->CastTo<FActorTreeItem>();
			if (!Is)
			{
				return SNullWidget::NullWidget;
			}
			const TWeakObjectPtr<AActor> Actor = Is->Actor;
			return SNew(SBox).HAlign(HAlign_Center).VAlign(VAlign_Center)
				.Visibility_Lambda([Actor] { return Actor.IsValid() && PurrHints::Of(Actor.Get()).IsShown() ? EVisibility::Visible : EVisibility::Hidden; })
				.ToolTipText_Lambda([Actor] { return Actor.IsValid() ? FText::FromString(PurrHints::Of(Actor.Get()).Tip()) : FText(); })
				[
					SNew(SImage).Image(FAppStyle::GetBrush("Icons.FilledCircle")).DesiredSizeOverride(FVector2D(8, 8))
						.ColorAndOpacity_Lambda([Actor] { return Color(Actor.IsValid() && PurrHints::Of(Actor.Get()).Misses() ? EPurrHint::NotTaken : EPurrHint::Simulated); })
				];
		}
	};

	/** What the match takes of each component, in the Details of the Actor. In Play, why the match's values are greyed too. */
	class FPurrDetails : public IDetailCustomization
	{
	public:
		virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
		{
			TArray<TWeakObjectPtr<UObject>> All;
			Layout.GetObjectsBeingCustomized(All);
			const AActor* Actor = All.Num() == 1 ? Cast<AActor>(All[0].Get()) : nullptr;
			if (!Actor || Actor->IsTemplate())
			{
				return;
			}
			IDetailCategoryBuilder* Category = nullptr;
			const UWorld* World = Actor->GetWorld();
			const TWeakObjectPtr<UPurrMatch> Match = World && World->IsPlayInEditor() && World->GetGameInstance() ? World->GetGameInstance()->GetSubsystem<UPurrMatch>() : nullptr;
			if (Match.IsValid() && Match->IsRunning() && !Match->WhyFixed().IsEmpty())
			{
				const FText Name = LOCTEXT("Fixed", "Can't be changed now");
				Category = &Layout.EditCategory("PurrNetCheetah", LOCTEXT("Category", "In the Match"), ECategoryPriority::Uncommon);
				Category->AddCustomRow(Name)
					.NameContent()[SNew(STextBlock).Text(Name).Font(IDetailLayoutBuilder::GetDetailFont())]
					.ValueContent().MinDesiredWidth(200).MaxDesiredWidth(600)
					[
						SNew(STextBlock).Text_Lambda([Match] { return Match.IsValid() ? FText::FromString(Match->WhyFixed()) : FText(); }).AutoWrapText(true)
							.Font(IDetailLayoutBuilder::GetDetailFont())
					];
			}
			if (!GetDefault<UPurrEditorSettings>()->bHintInDetails)
			{
				return;
			}
			for (const FPurrHint::FRow& Row : PurrHints::Of(Actor).Rows)
			{
				if (Row.Is == EPurrHint::Unreal)
				{
					continue;
				}
				if (!Category)
				{
					Category = &Layout.EditCategory("PurrNetCheetah", LOCTEXT("Category", "In the Match"), ECategoryPriority::Uncommon);
				}
				const FText Name = FText::FromString(Row.Name), Why = FText::FromString(Row.Why);
				Category->AddCustomRow(Name)
					.NameContent()[SNew(STextBlock).Text(Name).Font(IDetailLayoutBuilder::GetDetailFont())]
					.ValueContent().MinDesiredWidth(200).MaxDesiredWidth(600)
					[
						SNew(STextBlock).Text(FText::Format(LOCTEXT("Row", "{0}: {1}"), FText::FromString(Word(Row.Is)), Why)).ColorAndOpacity(Color(Row.Is)).AutoWrapText(true)
							.Font(IDetailLayoutBuilder::GetDetailFont())
					];
			}
		}
	};
}

FString FPurrHint::Tip() const
{
	FString Out = bSimulated ? TEXT("In the match, on every machine") : bLinks ? TEXT("Links of the match") : TEXT("Scenery of the match");
	FString Rest;
	for (const FRow& Row : Rows)
	{
		if (Row.Is == EPurrHint::Unreal)
		{
			Rest += (Rest.IsEmpty() ? TEXT("") : TEXT(", ")) + Row.Name;
		}
		else
		{
			Out += FString::Printf(TEXT("\n%s (%s): %s"), *Row.Name, Word(Row.Is), *Row.Why);
		}
	}
	return Rest.IsEmpty() ? Out : Out + TEXT("\nUnreal's alone: ") + Rest;
}

const FPurrHint& PurrHints::Of(const AActor* Actor)
{
	if (const FPurrHint* Had = Worked.Find(Actor))
	{
		return *Had;
	}
	return Worked.Add(Actor, Work(Actor));
}

void PurrHints::Begin()
{
	FSceneOutlinerModule& Outliner = FModuleManager::LoadModuleChecked<FSceneOutlinerModule>("SceneOutliner");
	Outliner.RegisterDefaultColumnType<FPurrColumn>(FSceneOutlinerColumnInfo(ESceneOutlinerColumnVisibility::Visible, 15, FCreateSceneOutlinerColumn(), true, TOptional<float>(), LOCTEXT("ColumnName", "PurrNet Cheetah")));
	FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").RegisterCustomClassLayout(ASimulatedActor::StaticClass()->GetFName(),
		FOnGetDetailCustomizationInstance::CreateLambda([]() -> TSharedRef<IDetailCustomization> { return MakeShared<FPurrDetails>(); }));
	Changed = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([](UObject* What, FPropertyChangedEvent&) { Forget(What); });
	Listed = GEngine->OnLevelActorListChanged().AddStatic(&ForgetAll);
	Undone = FEditorDelegates::PostUndoRedo.AddStatic(&ForgetAll);
}

void PurrHints::End()
{
	if (!Changed.IsValid())
	{
		return;
	}
	if (FSceneOutlinerModule* Outliner = FModuleManager::GetModulePtr<FSceneOutlinerModule>("SceneOutliner"))
	{
		Outliner->UnRegisterColumnType<FPurrColumn>();
	}
	if (FPropertyEditorModule* Details = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
	{
		if (UObjectInitialized()) Details->UnregisterCustomClassLayout(ASimulatedActor::StaticClass()->GetFName());
	}
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(Changed);
	FEditorDelegates::PostUndoRedo.Remove(Undone);
	if (GEngine)
	{
		GEngine->OnLevelActorListChanged().Remove(Listed);
	}
	Changed.Reset();
	ForgetAll();
}

#undef LOCTEXT_NAMESPACE
