#pragma once

#include "CoreMinimal.h"
#include "K2Node.h"
#include "K2Node_MatchCommand.generated.h"

class UK2Node_CustomEvent;

/**
 * Right after a Custom Event, makes it a command: calling the event sends it and what it takes to the match, which runs
 * the nodes after this one on every machine. COMMAND(WithSender) in C++.
 */
UCLASS()
class PURRGRAPH_API UK2Node_MatchCommand : public UK2Node
{
	GENERATED_BODY()

public:
	/** Only the Actor's owner may ask. The server drops it from anyone else. */
	UPROPERTY(EditAnywhere, Category = "Match")
	bool bWithOwnership = false;

	/**
	 * Keep it on the server. No other player gets what it was sent with, even one who sees the Actor. They get its results, of what they
	 * can see. In a game that hides nothing it changes nothing.
	 */
	UPROPERTY(EditAnywhere, Category = "Match")
	bool bSecret = false;

	/** Include this command only in development matches and list it in the console. */
	UPROPERTY(EditAnywhere, Category = "Match")
	bool bDev = false;

	/** Dev only. Run the Custom Event on this machine, without sending it to the match. */
	UPROPERTY(EditAnywhere, Category = "Match", meta = (EditCondition = "bDev"))
	bool bLocal = false;

	static const FName PN_Sender;

	/** The Custom Event it's wired to, null where it isn't right after one. */
	const UK2Node_CustomEvent* GetCommand() const;
	/** The node that makes an event a command, null for one that isn't. */
	static const UK2Node_MatchCommand* Of(const UEdGraphNode* Event);
	/** Whether a command can take one from Unreal. */
	static bool Takes(const FEdGraphPinType& Type);

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
	virtual bool IsCompatibleWithGraph(const UEdGraph* Graph) const override;
	virtual bool ShouldShowNodeProperties() const override { return true; }
	virtual void ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual FText GetMenuCategory() const override;
};
