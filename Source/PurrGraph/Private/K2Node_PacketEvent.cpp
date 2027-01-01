#include "K2Node_PacketEvent.h"

#include "BlueprintActionDatabaseRegistrar.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "GraphEditorSettings.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "KismetCompiler.h"
#include "KismetCompilerMisc.h"
#include "PurrPacketNodes.h"
#include "Simulated.h"
#include "Styling/AppStyle.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "Purr"

using S = UEdGraphSchema_K2;

const FName UK2Node_PacketEvent::PN_Sender = TEXT("Sender");
const FName UK2Node_PacketEvent::PN_Packet = TEXT("Packet");

void UK2Node_PacketEvent::AllocateDefaultPins()
{
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then);
	CreatePin(EGPD_Output, S::PC_Struct, FPlayerID::StaticStruct(), PN_Sender)->PinToolTip = TEXT("The player whose machine sent it.");
	if (Packet)
	{
		CreatePin(EGPD_Output, S::PC_Struct, Packet, PN_Packet);
	}
	Super::AllocateDefaultPins();
}

FText UK2Node_PacketEvent::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return FText::Format(LOCTEXT("OnPacket", "On {0} (Packet)"), Packet ? Packet->GetDisplayNameText() : LOCTEXT("NoPacketName", "None"));
}

FText UK2Node_PacketEvent::GetTooltipText() const
{
	return LOCTEXT("OnPacketTip", "Runs on this machine for each packet of this structure that another player's machine sends it with Send Packet, for as long as this is in the game. It's outside the match and changes nothing in it.");
}

FText UK2Node_PacketEvent::GetKeywords() const
{
	return LOCTEXT("PacketKeywords", "purr cheetah voice chat unreliable network message rpc subscribe receive");
}

FLinearColor UK2Node_PacketEvent::GetNodeTitleColor() const
{
	return GetDefault<UGraphEditorSettings>()->EventNodeTitleColor;
}

FSlateIcon UK2Node_PacketEvent::GetIconAndTint(FLinearColor& OutColor) const
{
	return FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.Event_16x");
}

bool UK2Node_PacketEvent::IsCompatibleWithGraph(const UEdGraph* Graph) const
{
	return Graph->GetSchema()->GetGraphType(Graph) == GT_Ubergraph && Super::IsCompatibleWithGraph(Graph);
}

bool UK2Node_PacketEvent::HasExternalDependencies(TArray<UStruct*>* OptionalOutput) const
{
	if (Packet && OptionalOutput)
	{
		OptionalOutput->AddUnique(Packet);
	}
	const bool bSuper = Super::HasExternalDependencies(OptionalOutput);
	return bSuper || Packet;
}

void UK2Node_PacketEvent::ValidateNodeDuringCompilation(FCompilerResultsLog& MessageLog) const
{
	Super::ValidateNodeDuringCompilation(MessageLog);
	if (!Packet)
	{
		MessageLog.Error(*LOCTEXT("NoPacket", "@@ has lost its packet: the C++ USTRUCT was renamed or removed, or the structure's asset deleted. Delete the node, and add the one for the packet it should hear.").ToString(), this);
	}
}

void UK2Node_PacketEvent::ExpandNode(FKismetCompilerContext& CompilerContext, UEdGraph* SourceGraph)
{
	Super::ExpandNode(CompilerContext, SourceGraph);
	if (Packet)
	{
		UK2Node_CustomEvent* Event = CompilerContext.SpawnIntermediateNode<UK2Node_CustomEvent>(this, SourceGraph);
		// A structure made in the editor may be moved or renamed with no Blueprint compiled for it, so its name isn't in here
		Event->CustomFunctionName = *FString::Printf(TEXT("OnPacket_%08x"), NodeGuid.A ^ NodeGuid.B ^ NodeGuid.C ^ NodeGuid.D);
		Event->bInternalEvent = true;
		Event->AllocateDefaultPins();
		for (const FName Name : { PN_Sender, PN_Packet })
		{
			UEdGraphPin* Says = FindPinChecked(Name);
			CompilerContext.MovePinLinksToIntermediate(*Says, *Event->CreateUserDefinedPin(Name, Says->PinType, EGPD_Output, false));
		}
		UK2Node_PacketHeard* Heard = CompilerContext.SpawnIntermediateNode<UK2Node_PacketHeard>(this, SourceGraph);
		Heard->Packet = Packet;
		Heard->Function = Event->CustomFunctionName;
		Heard->AllocateDefaultPins();
		Event->FindPinChecked(S::PN_Then)->MakeLinkTo(Heard->GetExecPin());
		CompilerContext.MovePinLinksToIntermediate(*FindPinChecked(S::PN_Then), *Heard->FindPinChecked(S::PN_Then));
	}
	BreakAllNodeLinks();
}

void UK2Node_PacketEvent::GetMenuActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	auto Spawns = [Class = GetClass()](const UScriptStruct* Struct)
	{
		UBlueprintNodeSpawner* Spawner = UBlueprintNodeSpawner::Create(Class);
		Spawner->CustomizeNodeDelegate = UBlueprintNodeSpawner::FCustomizeNodeDelegate::CreateLambda([Its = TWeakObjectPtr<UScriptStruct>(const_cast<UScriptStruct*>(Struct))](UEdGraphNode* Node, bool)
		{
			CastChecked<UK2Node_PacketEvent>(Node)->Packet = Its.Get();
		});
		return Spawner;
	};
	// A structure made in the editor may be a packet, kept under its asset (K2Node_MatchEvent.cpp)
	ActionRegistrar.RegisterStructActions(FBlueprintActionDatabaseRegistrar::FMakeStructSpawnerDelegate::CreateLambda([&Spawns](const UScriptStruct* Struct) -> UBlueprintNodeSpawner*
	{
		return Struct->IsNative() ? nullptr : Spawns(Struct);
	}));
	if (!ActionRegistrar.IsOpenForRegistration(GetClass()))
	{
		return;
	}
	for (TObjectIterator<UScriptStruct> It; It; ++It)
	{
		if (*It != FMatchPacket::StaticStruct() && It->IsChildOf(FMatchPacket::StaticStruct()) && S::IsAllowableBlueprintVariableType(*It))
		{
			ActionRegistrar.AddBlueprintAction(GetClass(), Spawns(*It));
		}
	}
}

FText UK2Node_PacketEvent::GetMenuCategory() const
{
	return LOCTEXT("PacketCategory", "Cheetah|Packets");
}

FBlueprintNodeSignature UK2Node_PacketEvent::GetSignature() const
{
	FBlueprintNodeSignature Signature = Super::GetSignature();
	Signature.AddNamedValue(TEXT("Packet"), GetPathNameSafe(Packet));
	return Signature;
}

void UK2Node_PacketHeard::AllocateDefaultPins()
{
	CreatePin(EGPD_Input, S::PC_Exec, S::PN_Execute);
	CreatePin(EGPD_Output, S::PC_Exec, S::PN_Then);
	Super::AllocateDefaultPins();
}

FNodeHandlingFunctor* UK2Node_PacketHeard::CreateNodeHandler(FKismetCompilerContext& CompilerContext) const
{
	return new FKCHandler_Passthru(CompilerContext);
}

UClass* UK2Node_PacketHeard::GetDynamicBindingClass() const
{
	return UPurrPacketHandlers::StaticClass();
}

void UK2Node_PacketHeard::RegisterDynamicBinding(UDynamicBlueprintBinding* BindingObject) const
{
	FPurrPacketHandler Handler;
	Handler.Packet = Packet;
	Handler.Function = Function;
	CastChecked<UPurrPacketHandlers>(BindingObject)->Handlers.Add(Handler);
}

#undef LOCTEXT_NAMESPACE
