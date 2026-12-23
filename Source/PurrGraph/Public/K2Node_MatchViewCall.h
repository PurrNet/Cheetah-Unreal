#pragma once

#include "CoreMinimal.h"
#include "K2Node.h"
#include "K2Node_MatchViewCall.generated.h"

class UK2Node_Event;

/**
 * Right after a Custom Event or an interface's event, makes it a view call: a simulated graph that calls the event has every machine run the nodes
 * after this one, for what a player sees and hears. VIEW_CALL() in C++.
 */
UCLASS()
class PURRGRAPH_API UK2Node_MatchViewCall : public UK2Node
{
	GENERATED_BODY()

public:
	/** Wait until the server has confirmed what called it, for what mustn't be taken back: a death, a goal. */
	UPROPERTY(EditAnywhere, Category = "Match")
	bool bVerified = false;

	/** The Custom Event or the interface's event it's wired to, null where it isn't right after one. */
	const UK2Node_Event* GetViewCall() const;
	/** The node that makes an event a view call, null for one that isn't. */
	static const UK2Node_MatchViewCall* Of(const UEdGraphNode* Event);
	/** Whether the match can hand a view call one. */
	static bool Takes(const FEdGraphPinType& Type);

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
	virtual bool IsCompatibleWithGraph(const UEdGraph* Graph) const override;
	virtual bool ShouldShowNodeProperties() const override { return true; }
	virtual void EarlyValidation(FCompilerResultsLog& MessageLog) const override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual FText GetMenuCategory() const override;
};
