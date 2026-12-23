#pragma once

#include "CoreMinimal.h"
#include "K2Node.h"
#include "K2Node_CopyMatchField.generated.h"

class ASimulatedActor;
class USimulatedComponent;

/**
 * One variable of every Actor of a class, or where each of them is, in an array: for a health bar each, an instanced mesh or a
 * Niagara system of thousands, in one node. UPurrMatch::CopyTo in C++.
 */
UCLASS()
class PURRGRAPH_API UK2Node_CopyMatchField : public UK2Node
{
	GENERATED_BODY()

public:
	/** The simulated Actors it reads, and those of the classes that derive from it. */
	UPROPERTY(EditAnywhere, Category = "Match", meta = (AllowAbstract = "true"))
	TSubclassOf<ASimulatedActor> Class;

	/** To read a variable of a Simulated Component that they have. */
	UPROPERTY(EditAnywhere, Category = "Match", meta = (AllowAbstract = "true"))
	TSubclassOf<USimulatedComponent> Component;

	/** Which variable. Actor Location, Actor Rotation and Actor Transform are where each of them is. */
	UPROPERTY(EditAnywhere, Category = "Match", meta = (GetOptions = "GetFields"))
	FName Field;

	static const FName PN_Values;

	UFUNCTION()
	TArray<FString> GetFields() const;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FText GetKeywords() const override;
	virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
	virtual bool ShouldShowNodeProperties() const override { return true; }
	virtual bool HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
	virtual void EarlyValidation(FCompilerResultsLog& MessageLog) const override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual FText GetMenuCategory() const override;

private:
	const FProperty* GetVariable() const;
};
