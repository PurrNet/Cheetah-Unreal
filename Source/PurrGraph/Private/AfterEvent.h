#pragma once

#include "CoreMinimal.h"

class UEdGraphNode;
class UK2Node_Event;

namespace Purr
{
	/** The event a node is wired to, right after it, null for any other place: a Custom Event, or one of an interface's. */
	const UK2Node_Event* EventBefore(const UEdGraphNode* Node);
	/** The node right after an event, null for none. */
	const UEdGraphNode* NodeAfter(const UEdGraphNode* Event);
	/** Whether a node may go after a Custom Event of this graph, which a simulated class's Blueprint has. */
	bool IsEventGraph(const UEdGraph* Graph);
}
