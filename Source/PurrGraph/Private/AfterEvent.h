#pragma once

#include "CoreMinimal.h"

class UEdGraphNode;
class UK2Node_CustomEvent;

namespace Purr
{
	/** The Custom Event a node is wired to, right after it, null for any other place. */
	const UK2Node_CustomEvent* EventBefore(const UEdGraphNode* Node);
	/** The node right after an event, null for none. */
	const UEdGraphNode* NodeAfter(const UEdGraphNode* Event);
	/** Whether a node may go after a Custom Event of this graph, which a simulated class's Blueprint has. */
	bool IsEventGraph(const UEdGraph* Graph);
}
