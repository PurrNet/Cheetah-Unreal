#pragma once

#include "CoreMinimal.h"
#include "Engine/MemberReference.h"
#include "K2Node.h"
#include "K2Node_MatchEvent.generated.h"

UENUM()
enum class EMatchHeard : uint8 { Event, PlayerJoined, PlayerLeft, Input, Changed, Shown, Hidden };

/** Hears an event of the match: ON(Damage), or ON(Damage, Local) on this machine alone. Or a variable that changed: ON_CHANGED(Hp). Or this machine being shown the Actor or no longer: ON(Shown, Local). Or runs each tick with the player's input: SIMULATE(WithOwner) void Tick(const FAim& Input). */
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

	/** The variable it hears change: the Blueprint's own, or one it has from what it derives from. */
	UPROPERTY()
	FMemberReference Field;

	/** The class that has the variable, for the graph's menu alone. */
	UPROPERTY(Transient)
	TObjectPtr<UClass> Of;

	/** Whether this machine runs it, in Unreal, or the match does, on every machine. */
	UPROPERTY()
	bool bLocal = false;

	/** Once the server confirmed it, and not as soon as this machine predicts it. For a score or a kill feed. */
	UPROPERTY(EditAnywhere, Category = "Match", meta = (EditCondition = "bLocal && Hears != EMatchHeard::Shown && Hears != EMatchHeard::Hidden", EditConditionHides, HideEditConditionToggle))
	bool bVerified = false;

	/** Only for Actors a player owns. */
	UPROPERTY(EditAnywhere, Category = "Match")
	bool bWithOwner = false;

	static const FName PN_Event;
	static const FName PN_Input; // Apart: MSVC refuses a second name in one declaration of a DLL's class (C2487)
	static const FName PN_Was;
	static const FName PN_Now;

	/** What its method is called, the same each time it's built. */
	FName MethodName() const;
	/** As ON(...) has it: Damage for FDamage. An input's is its struct's, Aim for FAim, and a change's is the variable's. */
	FString EventName() const;
	/** Whether the two are run by the same thing, and so one after the other. */
	bool HearsWhat(const UK2Node_MatchEvent& Other) const;
	/** Whether the match says when it changes: not of text, an array, a map, a set, or a struct with one in it. */
	static bool CanWatch(const FProperty* Property);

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
	virtual bool IsActionFilteredOut(const FBlueprintActionFilter& Filter) override;
	virtual void HandleVariableRenamed(UBlueprint* InBlueprint, UClass* InVariableClass, UEdGraph* InGraph, const FName& InOldVarName, const FName& InNewVarName) override;
	virtual bool ReferencesVariable(const FName& InVarName, const UStruct* InScope) const override;

private:
	const FProperty* Watched() const;
};
