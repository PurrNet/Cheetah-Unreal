#pragma once

#include "CoreMinimal.h"
#include "K2Node.h"
#include "K2Node_StateMachine.generated.h"

/**
 * A state machine over one of the Blueprint's own enum variables, wired to State: set the variable to change state.
 * Running the node enters a state set since it last ran (the old state's Exit, then the new one's Enter), then runs
 * the state's own pin. TStateMachine in C++, its Run(this) where the node runs.
 */
UCLASS()
class PURRGRAPH_API UK2Node_StateMachine : public UK2Node
{
	GENERATED_BODY()

public:
	/** What Restart State Machine and Ticks In State call it. One node a name in a Blueprint. */
	UPROPERTY(EditAnywhere, Category = "State Machine")
	FName MachineName = TEXT("Machine");

	/** A pin for each state that runs when the state is entered. */
	UPROPERTY(EditAnywhere, Category = "State Machine")
	bool bEnters = false;

	/** A pin for each state that runs when it's left. */
	UPROPERTY(EditAnywhere, Category = "State Machine")
	bool bExits = false;

	/** The State pin's enum: the first variable wired to it sets it, and here it's changed for a variable of another. */
	UPROPERTY(EditAnywhere, Category = "State Machine")
	TObjectPtr<UEnum> Enum;

	static const FName PN_State;

	/** The states' names, in the enum's order, its hidden and MAX entries left out. */
	TArray<FString> States() const;
	/** The pin of a state's part, "Enter", "Simulate" or "Exit": null where the node has none. */
	UEdGraphPin* PartPin(const FString& State, const TCHAR* Part) const;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FText GetKeywords() const override;
	virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
	virtual bool IsCompatibleWithGraph(const UEdGraph* Graph) const override;
	virtual bool ShouldShowNodeProperties() const override { return true; }
	virtual void NotifyPinConnectionListChanged(UEdGraphPin* Pin) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual FText GetMenuCategory() const override;

private:
	void Check(FCompilerResultsLog& MessageLog) const;
};
