#pragma once

#include "CoreMinimal.h"
#include "K2Node.h"
#include "K2Node_MatchEvent.generated.h"

UENUM()
enum class EMatchHeard : uint8 { Event, PlayerJoined, PlayerLeft, Input };

/** Hears an event of the match: ON(Damage), or ON(Damage, Local) on this machine alone. Or runs each tick with the player's input: SIMULATE(WithOwner) void Tick(const FAim& Input). */
UCLASS()
class PURRGRAPH_API UK2Node_MatchEvent : public UK2Node
{
	GENERATED_BODY()

public:
	UPROPERTY()
	EMatchHeard Hears = EMatchHeard::Event;

	/** A C++ USTRUCT(BlueprintType) that derives from FMatchEvent, or from FMatchInput. None for a player who joins or leaves. */
	UPROPERTY()
	TObjectPtr<UScriptStruct> Event;

	/** Whether this machine runs it, in Unreal, or the match does, on every machine. */
	UPROPERTY()
	bool bLocal = false;

	/** Once the server confirmed it, and not as soon as this machine predicts it. For a score or a kill feed. */
	UPROPERTY(EditAnywhere, Category = "Match", meta = (EditCondition = "bLocal", EditConditionHides, HideEditConditionToggle))
	bool bVerified = false;

	/** Only for Actors a player owns. */
	UPROPERTY(EditAnywhere, Category = "Match")
	bool bWithOwner = false;

	static const FName PN_Event;
	static const FName PN_Input; // Apart: MSVC refuses a second name in one declaration of a DLL's class (C2487)

	/** What its method is called, the same each time it's built. */
	FName MethodName() const;
	/** As ON(...) has it: Damage for FDamage. An input's is its struct's, Aim for FAim. */
	FString EventName() const;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
	virtual bool IsCompatibleWithGraph(const UEdGraph* Graph) const override;
	virtual bool DrawNodeAsEntry() const override { return true; }
	virtual bool ShouldShowNodeProperties() const override { return true; }
	virtual bool NodeCausesStructuralBlueprintChange() const override { return true; }
	virtual bool HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const override;
	virtual void ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual FText GetMenuCategory() const override;
	virtual FBlueprintNodeSignature GetSignature() const override;
};
