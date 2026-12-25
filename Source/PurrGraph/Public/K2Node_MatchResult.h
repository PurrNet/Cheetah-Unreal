#pragma once

#include "CoreMinimal.h"
#include "K2Node.h"
#include "K2Node_MatchResult.generated.h"

/**
 * What the match comes to, Match::Result<FRaceResult>(): set in a simulated graph, and read in any, still after the match. A
 * game has one, a C++ USTRUCT(BlueprintType) that derives from FMatchResult or a structure made in the editor.
 */
UCLASS()
class PURRGRAPH_API UK2Node_MatchResult : public UK2Node
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UScriptStruct> Struct;

	/** Whether it sets the result. Else it gives it. */
	UPROPERTY()
	bool bSets = false;

	static const FName PN_Result;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FText GetKeywords() const override;
	virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
	virtual bool IsNodePure() const override { return !bSets; }
	virtual bool IsCompatibleWithGraph(const UEdGraph* Graph) const override;
	virtual bool HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const override;
	virtual void EarlyValidation(FCompilerResultsLog& MessageLog) const override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual FText GetMenuCategory() const override;
	virtual FBlueprintNodeSignature GetSignature() const override;
};
