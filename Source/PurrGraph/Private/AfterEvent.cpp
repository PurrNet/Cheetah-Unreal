#include "AfterEvent.h"

#include "EdGraphSchema_K2.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

const UK2Node_Event* Purr::EventBefore(const UEdGraphNode* Node)
{
	const UEdGraphPin* Pin = Node->FindPin(S::PN_Execute);
	const UEdGraphPin* From = Pin && Pin->LinkedTo.Num() == 1 ? FBlueprintEditorUtils::FindFirstCompilerRelevantLinkedPin(Pin->LinkedTo[0]) : nullptr;
	const UK2Node_Event* Event = From ? Cast<UK2Node_Event>(From->GetOwningNode()) : nullptr;
	return Event && (Event->IsA<UK2Node_CustomEvent>() || Event->IsInterfaceEventNode()) ? Event : nullptr;
}

const UEdGraphNode* Purr::NodeAfter(const UEdGraphNode* Event)
{
	const UEdGraphPin* Then = Event ? Event->FindPin(S::PN_Then) : nullptr;
	const UEdGraphPin* To = Then && Then->LinkedTo.Num() ? FBlueprintEditorUtils::FindFirstCompilerRelevantLinkedPin(Then->LinkedTo[0]) : nullptr;
	return To ? To->GetOwningNode() : nullptr;
}

bool Purr::IsEventGraph(const UEdGraph* Graph)
{
	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(Graph);
	return Blueprint && IsSimulated(Blueprint->ParentClass) && Graph->GetSchema()->GetGraphType(Graph) == GT_Ubergraph;
}
