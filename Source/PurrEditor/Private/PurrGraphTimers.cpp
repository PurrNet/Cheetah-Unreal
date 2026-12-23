// Unreal's timer nodes in a simulated graph, as the match's timers by the names simulated C++ has for them
// (notes/unreal/timers.md). A Blueprint knows a timer by the event it calls, so a node that sets one again starts it over:
// each event a node sets a timer of has a handle of its own in its class, Timer_Reload, which a Return Value is a copy of

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CreateDelegate.h"
#include "K2Node_Event.h"
#include "K2Node_Self.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "PurrNames.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

bool FPurrGraphWriter::IsTimer(const UFunction* Function)
{
	return Function && Function->GetOwnerClass() == UKismetSystemLibrary::StaticClass() && Function->GetName().Contains(TEXT("Timer"));
}

// What a node's timer calls, by its Event or its Function Name: the object, and `&ABP_Gun::Reload`. False once said
bool FPurrGraphWriter::TimerEvent(const UK2Node_CallFunction* Node, FTimed& Is)
{
	const UEdGraphPin* Event = Node->FindPin(TEXT("Delegate"), EGPD_Input);
	const UEdGraphPin* Named = Node->FindPin(TEXT("FunctionName"), EGPD_Input);
	const UEdGraphPin* Object = Past(Node->FindPin(TEXT("Object"), EGPD_Input));
	FName Name;
	if (Event)
	{
		const UEdGraphPin* From = Past(Event);
		const UEdGraphNode* Gives = From ? From->GetOwningNode() : nullptr;
		if (const UK2Node_CreateDelegate* Create = Cast<UK2Node_CreateDelegate>(Gives))
		{
			Name = Create->GetFunctionName();
			Object = Past(Create->GetObjectInPin());
		}
		else if (const UK2Node_Event* Custom = Cast<UK2Node_Event>(Gives))
		{
			Name = Custom->GetFunctionName();
		}
		else
		{
			Fail(Node, TEXT("Wire its Event to a Custom Event's red square, or to a Create Event node: the match's build reads what the timer calls."));
			return false;
		}
	}
	else if (!Named || Named->LinkedTo.Num() || Named->DefaultValue.IsEmpty())
	{
		Fail(Node, TEXT("Type the function's name in Function Name, with no wire to it: the match's build reads what the timer calls."));
		return false;
	}
	else
	{
		Name = FName(*Named->DefaultValue);
	}
	const UClass* Class = FBlueprintEditorUtils::FindBlueprintForNodeChecked(Node)->GeneratedClass;
	Is.Object = TEXT("this");
	if (Object && !Cast<UK2Node_Self>(Object->GetOwningNode()))
	{
		UClass* Of = Cast<UClass>(Object->PinType.PinSubCategoryObject.Get());
		Class = Of ? Of->GetAuthoritativeClass() : nullptr;
		Is.Object = Out(Object);
		Is.On = TEXT("(") + Is.Object + TEXT(")->");
	}
	const UFunction* Calls = Class ? Class->FindFunctionByName(Name) : nullptr;
	const UClass* Of = Calls ? Calls->GetOwnerClass()->GetAuthoritativeClass() : nullptr;
	if (!Purr::IsSimulated(Of))
	{
		Fail(Node, FString::Printf(TEXT("%s has no simulated event or function '%s' for the timer to call."), *GetNameSafe(Class), *Name.ToString()));
		return false;
	}
	if (Calls->NumParms)
	{
		Fail(Node, FString::Printf(TEXT("A timer calls an event that takes nothing and gives nothing back. Keep what '%s' needs in a variable."), *Name.ToString()));
		return false;
	}
	NameOf(Of);
	if (Of->ClassGeneratedBy && !Owner.Has(Of, Name))
	{
		Fail(Node, FString::Printf(TEXT("'%s' has nothing wired to it, so the timer would do nothing."), *Name.ToString()));
		return false;
	}
	Owner.Need(Of, Name, Node);
	const FString Code = Purr::CodeName(Name.ToString());
	Is.Method = TEXT("&") + Purr::CodeName(*Of) + TEXT("::") + Code;
	// Its handle is where the event is, or, for one of C++'s, in the first Blueprint under that class
	Is.Holds = Of->ClassGeneratedBy ? Of : nullptr;
	for (const UClass* One = Class; !Of->ClassGeneratedBy && One->ClassGeneratedBy; One = One->GetSuperClass())
	{
		Is.Holds = One;
	}
	Is.Handle = TEXT("Timer_") + Code;
	return true;
}

// The handle of the timer that calls it, declared in its class. Empty once said
FString FPurrGraphWriter::TimerHandle(const UK2Node_CallFunction* Node, const FTimed& Timed)
{
	if (!Timed.Holds)
	{
		return Fail(Node, TEXT("The match keeps a timer in the Blueprint of what it calls, and this object is of a C++ class. Give that class a function that sets the timer, and call it here."));
	}
	NameOf(Timed.Holds);
	Owner.AddTimer(Timed.Holds, Timed.Handle);
	return Timed.On + Timed.Handle;
}

// Set Timer by Event and by Function Name, for Next Tick or not, and what changes one
void FPurrGraphWriter::RunTimer(const UK2Node_CallFunction* Node)
{
	FString Name = Node->GetTargetFunction()->GetName();
	Name.RemoveFromStart(TEXT("K2_"));
	const UEdGraphPin* Return = Node->FindPin(S::PN_ReturnValue, EGPD_Output);
	const bool bKept = Return && Return->LinkedTo.Num();
	if (!Name.StartsWith(TEXT("SetTimer")))
	{
		const FString Does = TimerCall(Node);
		if (Name == TEXT("InvalidateTimerHandle") && bKept)
		{
			Put(Node, Does + TEXT(";"));
			Put(Node, Keep(Return) + TEXT(" = ") + In(Node, TEXT("Handle")) + TEXT(";"));
			return;
		}
		Put(Node, (bKept ? Keep(Return) + TEXT(" = ") : FString()) + Does + TEXT(";"));
		return;
	}
	FTimed Timed;
	if (!TimerEvent(Node, Timed))
	{
		return;
	}
	if (Name.StartsWith(TEXT("SetTimerForNextTick")))
	{
		Put(Node, (bKept ? Keep(Return) + TEXT(" = ") : FString()) + TEXT("GetWorldTimerManager().SetTimerForNextTick(") + Timed.Object + TEXT(", ") + Timed.Method + TEXT(");"));
		return;
	}
	const FString Handle = TimerHandle(Node, Timed);
	if (Handle.IsEmpty())
	{
		return;
	}
	auto Said = [this, Node](const TCHAR* Pin) // Whether it's anything but 0
	{
		const UEdGraphPin* Is = Node->FindPin(FName(Pin), EGPD_Input);
		return Is && (Past(Is) || FCString::Atof(*Is->DefaultValue) != 0);
	};
	FString Time = In(Node, TEXT("Time")), How = In(Node, TEXT("bLooping")), First;
	if (Said(TEXT("InitialStartDelay")) || Said(TEXT("InitialStartDelayVariance")))
	{
		const FString Waits = FString::Printf(TEXT("Seconds%d"), ++Made);
		Put(Node, TEXT("const float ") + Waits + TEXT(" = ") + Time + TEXT(";"));
		Time = Waits;
		First = Waits + TEXT(" + ") + In(Node, TEXT("InitialStartDelay"));
		if (Said(TEXT("InitialStartDelayVariance")))
		{
			const FString By = FString::Printf(TEXT("Seconds%d"), ++Made);
			Put(Node, TEXT("const float ") + By + TEXT(" = ") + In(Node, TEXT("InitialStartDelayVariance")) + TEXT(";"));
			First += FString::Printf(TEXT(" + Match::FRandRange(-%s, %s)"), *By, *By);
		}
	}
	const UEdGraphPin* Once = Node->FindPin(TEXT("bMaxOncePerFrame"), EGPD_Input);
	if (Once && (Past(Once) || Once->DefaultValue.ToBool()))
	{
		How = TEXT("{ .bLoop = ") + How + TEXT(", .bMaxOncePerFrame = ") + In(Once) + (First.IsEmpty() ? FString() : TEXT(", .FirstDelay = ") + First) + TEXT(" }");
	}
	else if (!First.IsEmpty())
	{
		How += TEXT(", ") + First;
	}
	Put(Node, TEXT("GetWorldTimerManager().SetTimer(") + Handle + TEXT(", ") + Timed.Object + TEXT(", ") + Timed.Method + TEXT(", ") + Time + TEXT(", ") + How + TEXT(");"));
	if (bKept)
	{
		Put(Node, Keep(Return) + TEXT(" = ") + Handle + TEXT(";"));
	}
}

// What a timer is asked or told, by Handle, by Function Name or by Event
FString FPurrGraphWriter::TimerCall(const UK2Node_CallFunction* Node)
{
	static const TMap<FString, const TCHAR*> Known = {
		{ TEXT("ClearTimer"), TEXT("ClearTimer") }, { TEXT("ClearAndInvalidateTimer"), TEXT("ClearTimer") }, { TEXT("PauseTimer"), TEXT("PauseTimer") },
		{ TEXT("UnPauseTimer"), TEXT("UnPauseTimer") }, { TEXT("IsTimerActive"), TEXT("IsTimerActive") }, { TEXT("IsTimerPaused"), TEXT("IsTimerPaused") },
		{ TEXT("TimerExists"), TEXT("TimerExists") }, { TEXT("GetTimerElapsedTime"), TEXT("GetTimerElapsed") }, { TEXT("GetTimerRemainingTime"), TEXT("GetTimerRemaining") },
	};
	FString Name = Node->GetTargetFunction()->GetName();
	Name.RemoveFromStart(TEXT("K2_"));
	const UEdGraphPin* Given = Node->FindPin(TEXT("Handle"), EGPD_Input);
	if (Given && !Past(Given))
	{
		return Fail(Node, TEXT("Wire a timer's handle to Handle: a variable set to what Set Timer by Event gives."));
	}
	FString Handle = Given ? In(Given) : FString();
	if (Name == TEXT("IsValidTimerHandle")) return TEXT("(") + Handle + TEXT(").IsValid()");
	if (Name == TEXT("InvalidateTimerHandle")) return Handle + TEXT(".Invalidate()");
	const bool bCopy = Name == TEXT("ClearTimerHandle"); // It clears the timer, and leaves the handle as it was
	Name.RemoveFromEnd(TEXT("Handle"));
	Name.RemoveFromEnd(TEXT("Delegate"));
	const TCHAR* const* Is = Known.Find(Name);
	if (!Is)
	{
		return Fail(Node, TEXT("The match's timers have no such node. They have Set Timer by Event and by Function Name, for Next Tick too, and by Handle or Function Name Clear, Pause, Unpause, "
			"Is Timer Active, Is Timer Paused, Does Timer Exist, Get Timer Elapsed Time and Get Timer Remaining Time."));
	}
	if (!Given)
	{
		FTimed Timed;
		if (!TimerEvent(Node, Timed))
		{
			return FString();
		}
		Handle = TimerHandle(Node, Timed);
	}
	else if (bCopy)
	{
		const FString Copy = FString::Printf(TEXT("Clears%d"), ++Made);
		Put(Node, TEXT("FTimerHandle ") + Copy + TEXT(" = ") + Handle + TEXT(";"));
		Handle = Copy;
	}
	return FString(TEXT("GetWorldTimerManager().")) + *Is + TEXT("(") + Handle + TEXT(")");
}
