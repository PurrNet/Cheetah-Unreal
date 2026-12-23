// A Physics Constraint's nodes in a simulated graph (notes/unreal/constraints.md): each is the C++ call of its name, which
// purr reads (compiler/unreal/constraints.inc), and what this machine's own events can't do with one.

#include "PurrGraphWriter.h"

#include "Components/PrimitiveComponent.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_VariableGet.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrNames.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

// A component of one of the two Actors: a variable that names one, its root, or what a trace met. An Actor is one body in the
// match, so any of its components is it
FString FPurrGraphWriter::Holder(const UK2Node_CallFunction* Node, const UEdGraphPin* Pin)
{
	const UEdGraphPin* From = Past(Pin);
	if (!From)
	{
		return TEXT("nullptr");
	}
	const UEdGraphNode* Of = From->GetOwningNode();
	const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Of);
	const FName Asks = Call ? Call->FunctionReference.GetMemberName() : NAME_None;
	const UClass* Class = Cast<UClass>(From->PinType.PinSubCategoryObject.Get());
	if (const UK2Node_VariableGet* Get = Cast<UK2Node_VariableGet>(Of); Get && !Get->VariableReference.IsLocalScope() && Class && Class->IsChildOf(USceneComponent::StaticClass())
		&& Get->GetVariableSourceClass() && Get->GetVariableSourceClass()->IsChildOf(AActor::StaticClass()))
	{
		return On(Of) + TEXT("GetRootComponent()");
	}
	if (Asks == TEXT("K2_GetRootComponent"))
	{
		return On(Of) + TEXT("GetRootComponent()");
	}
	if (Asks == TEXT("BreakHitResult") && From->PinName == TEXT("HitComponent"))
	{
		return TEXT("(") + In(Of, TEXT("Hit")) + TEXT(").GetComponent()");
	}
	return Fail(Node, FString::Printf(TEXT("Wire a component of one of the two Actors straight to '%s': a component's variable, an Actor's Root Component, or a trace's Hit Component. Each Actor is one body in the match."),
		*Pin->GetDisplayName().ToString()));
}

FString FPurrGraphWriter::ConstraintCall(const UK2Node_CallFunction* Node)
{
	const FName Name = Node->GetTargetFunction()->GetFName();
	const auto Call = [](const FString& Is, const FString& Function, const TArray<FString>& Takes) { return Is + Function + TEXT("(") + FString::Join(Takes, TEXT(", ")) + TEXT(")"); };
	TArray<FString> Takes;
	if (!Node->GetTargetFunction()->GetOwnerClass()->IsChildOf(UPhysicsConstraintComponent::StaticClass()))
	{
		// Its place's, as C++ has them. Sweep and Teleport are of what physics doesn't hold
		static const TSet<FName> Places = { "K2_GetComponentLocation", "K2_GetComponentRotation", "K2_SetWorldLocation", "K2_SetWorldRotation", "K2_SetWorldLocationAndRotation", "K2_SetRelativeLocation", "K2_SetRelativeRotation" };
		if (!Places.Contains(Name))
		{
			return Fail(Node, TEXT("Of a Physics Constraint's place the match has Get and Set World Location and World Rotation, and Set Relative Location and Relative Rotation. Move it before Set Constrained Components, which holds the two from there."));
		}
		for (const TCHAR* Pin : { TEXT("NewLocation"), TEXT("NewRotation") })
		{
			if (Node->FindPin(Pin, EGPD_Input))
			{
				Takes.Add(In(Node, Pin));
			}
		}
		return Call(On(Node), Name.ToString().RightChop(3), Takes);
	}
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->ParentPin || IsExec(Pin) || Pin->PinName == S::PN_Self || Pin->PinName == S::PN_ReturnValue)
		{
			continue;
		}
		if (Pin->Direction == EGPD_Output) // Get Constraint Force's two
		{
			Takes.Add(Keep(Pin));
			continue;
		}
		if (Name == GET_FUNCTION_NAME_CHECKED(UPhysicsConstraintComponent, SetConstrainedComponents))
		{
			const bool bNone = !Past(Pin) && (Pin->DefaultValue.IsEmpty() || Pin->DefaultValue == TEXT("None"));
			Takes.Add(Pin->PinType.PinCategory == S::PC_Object ? Holder(Node, Pin) : bNone ? FString(TEXT("NAME_None"))
				: Fail(Node, TEXT("An Actor is one body in the match, with none of its bones'. Leave Bone Name 1 and Bone Name 2 at None.")));
			continue;
		}
		if (Pin->PinType.PinCategory == S::PC_Byte && Past(Pin))
		{
			return Fail(Node, FString::Printf(TEXT("Choose '%s' on the node, with no wire to it: the match's build reads it. For one of two, branch to a node for each."), *Pin->GetDisplayName().ToString()));
		}
		Takes.Add(In(Pin));
	}
	return Call(On(Node), Name.ToString(), Takes);
}
