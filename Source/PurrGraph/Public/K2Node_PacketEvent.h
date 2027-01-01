#pragma once

#include "CoreMinimal.h"
#include "K2Node.h"
#include "K2Node_PacketEvent.generated.h"

/**
 * Hears one type of packet that other players' machines send this one with Send Packet, as UPurrMatch's Subscribe does in C++. In the
 * event graph of any Blueprint that lives in a game: an Actor, a component, a widget. It's this machine's, never the match's.
 */
UCLASS()
class PURRGRAPH_API UK2Node_PacketEvent : public UK2Node
{
	GENERATED_BODY()

public:
	/** A C++ USTRUCT(BlueprintType) that derives from FMatchPacket, or a structure made in the editor. */
	UPROPERTY()
	TObjectPtr<UScriptStruct> Packet;

	static const FName PN_Sender;
	static const FName PN_Packet;

	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
	virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
	virtual bool IsCompatibleWithGraph(const UEdGraph* Graph) const override;
	virtual bool DrawNodeAsEntry() const override { return true; }
	virtual bool NodeCausesStructuralBlueprintChange() const override { return true; }
	virtual bool HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const override;
	virtual void ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const override;
	virtual void ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph) override;
	virtual void GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const override;
	virtual FText GetMenuCategory() const override;
	virtual FBlueprintNodeSignature GetSignature() const override;
};

/** What the node above leaves right after its event as its Blueprint is compiled: that the class hears the packet with that event. It runs nothing, and no graph has one. */
UCLASS(Transient)
class UK2Node_PacketHeard : public UK2Node
{
	GENERATED_BODY()

public:
	UPROPERTY()
	TObjectPtr<UScriptStruct> Packet;

	UPROPERTY()
	FName Function;

	virtual void AllocateDefaultPins() override;
	virtual FNodeHandlingFunctor* CreateNodeHandler(FKismetCompilerContext& CompilerContext) const override;
	virtual UClass* GetDynamicBindingClass() const override;
	virtual void RegisterDynamicBinding(UDynamicBlueprintBinding* BindingObject) const override;
};
