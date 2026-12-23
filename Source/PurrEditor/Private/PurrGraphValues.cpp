// What the nodes of a simulated graph take and give, as expressions of simulated C++ (PurrGraphWriter.h)

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraph.h"
#include "InputAction.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_BreakStruct.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CallParentFunction.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_EnumEquality.h"
#include "K2Node_EnumInequality.h"
#include "K2Node_EnumLiteral.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_GetArrayItem.h"
#include "K2Node_Knot.h"
#include "K2Node_MakeArray.h"
#include "K2Node_MakeMap.h"
#include "K2Node_MakeSet.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_MatchEvent.h"
#include "K2Node_Select.h"
#include "K2Node_Self.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "PurrBody.h"
#include "PurrGraphForms.h"
#include "PurrNames.h"
#include "PurrNodes.h"
#include "PurrWheel.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

namespace
{
	FString Quoted(const FString& Said)
	{
		FString Out = Said;
		Out.ReplaceInline(TEXT("\\"), TEXT("\\\\"), ESearchCase::CaseSensitive);
		Out.ReplaceInline(TEXT("\""), TEXT("\\\""), ESearchCase::CaseSensitive);
		Out.ReplaceInline(TEXT("\r"), TEXT(""), ESearchCase::CaseSensitive);
		Out.ReplaceInline(TEXT("\n"), TEXT("\\n"), ESearchCase::CaseSensitive);
		Out.ReplaceInline(TEXT("\t"), TEXT("\\t"), ESearchCase::CaseSensitive);
		return TEXT("TEXT(\"") + Out + TEXT("\")");
	}

	// purr gives a spawned Actor what the lines after it set by its name alone, so a name stays one
	FString Wrapped(const FString& Value)
	{
		for (const TCHAR Letter : Value)
		{
			if (!FChar::IsAlnum(Letter) && Letter != '_')
			{
				return TEXT("(") + Value + TEXT(")");
			}
		}
		return Value;
	}

	FString Number(const FString& Said)
	{
		const FString Out = Said.IsEmpty() ? FString(TEXT("0")) : Said;
		return Out.Contains(TEXT(".")) || Out.Contains(TEXT("e")) ? Out : Out + TEXT(".0");
	}
}

const UEdGraphPin* FPurrGraphWriter::Past(const UEdGraphPin* Pin)
{
	const UEdGraphPin* From = Pin && Pin->LinkedTo.Num() ? Pin->LinkedTo[0] : nullptr;
	while (const UK2Node_Knot* Knot = From ? Cast<UK2Node_Knot>(From->GetOwningNode()) : nullptr)
	{
		const UEdGraphPin* Other = From->Direction == EGPD_Output ? Knot->GetInputPin() : Knot->GetOutputPin();
		From = Other && Other->LinkedTo.Num() ? Other->LinkedTo[0] : nullptr;
	}
	return From;
}

bool FPurrGraphWriter::IsExec(const UEdGraphPin* Pin)
{
	return Pin->PinType.PinCategory == S::PC_Exec;
}

bool FPurrGraphWriter::IsAction(const FEdGraphPinType& Type)
{
	const UClass* Class = Cast<UClass>(Type.PinSubCategoryObject.Get());
	return Type.PinCategory == S::PC_Object && !Type.IsContainer() && Class && Class->IsChildOf(UInputAction::StaticClass());
}

FString FPurrGraphWriter::TypeName(const FEdGraphPinType& Type)
{
	FString Is;
	const UObject* Of = Type.PinSubCategoryObject.Get();
	const FName Kind = Type.PinCategory;
	if (Kind == S::PC_Boolean) Is = TEXT("bool");
	else if (Kind == S::PC_Int) Is = TEXT("int32");
	else if (Kind == S::PC_Int64) Is = TEXT("int64");
	else if (Kind == S::PC_Real || Kind == S::PC_Float || Kind == S::PC_Double)
	{
		Is = Kind == S::PC_Float || Type.PinSubCategory == S::PC_Float ? TEXT("float") : TEXT("double");
	}
	else if (Kind == S::PC_String) Is = TEXT("FString");
	else if (Kind == S::PC_Byte || Kind == S::PC_Enum)
	{
		const UEnum* Enum = Cast<UEnum>(Of);
		Is = !Enum ? FString(TEXT("uint8")) : Enum->IsNative() ? Enum->CppType : FString();
	}
	else if (Kind == S::PC_Struct)
	{
		const UScriptStruct* Struct = Cast<UScriptStruct>(Of);
		Is = Struct && Struct->IsNative() ? Struct->GetStructCPPName() : FString();
	}
	else if (Kind == S::PC_Object || Kind == S::PC_Class)
	{
		const UClass* Class = Cast<UClass>(Of);
		if (Purr::IsSimulated(Class))
		{
			const FString Name = Purr::CodeName(*const_cast<UClass*>(Class)->GetAuthoritativeClass());
			Is = Kind == S::PC_Object ? Name + TEXT("*") : TEXT("TSubclassOf<") + Name + TEXT(">");
		}
		else if (Purr::IsPointedAt(Class) && Kind == S::PC_Object)
		{
			Is = TEXT("UPurrWheelComponent*"); // Whatever class of the project's gives it its settings
		}
	}
	if (Is.IsEmpty() || ((Type.IsSet() || Type.IsMap()) && !CanKey(Type)))
	{
		return FString();
	}
	if (Type.IsMap())
	{
		const FString Value = TypeName(FEdGraphPinType::GetPinTypeForTerminalType(Type.PinValueType));
		return Value.IsEmpty() ? FString() : TEXT("TMap<") + Is + TEXT(", ") + Value + TEXT(">");
	}
	if (Type.IsSet())
	{
		return TEXT("TSet<") + Is + TEXT(">");
	}
	return Type.IsArray() ? TEXT("TArray<") + Is + TEXT(">") : Is;
}

// What another Blueprint's name stands for has to be written too
FString FPurrGraphWriter::NameOf(const UClass* Class)
{
	Class = const_cast<UClass*>(Class)->GetAuthoritativeClass();
	Owner.Add(Class);
	return Purr::CodeName(*Class);
}

FString FPurrGraphWriter::In(const UEdGraphNode* Node, FName Pin)
{
	const UEdGraphPin* Found = Node->FindPin(Pin, EGPD_Input);
	return Found ? In(Found) : Fail(Node, FString::Printf(TEXT("It has no '%s', which a simulated graph reads. Right-click it and choose Refresh Nodes."), *Pin.ToString()));
}

FString FPurrGraphWriter::In(const UEdGraphPin* Pin)
{
	if (const UEdGraphPin* From = Past(Pin))
	{
		return Out(From);
	}
	if (Pin->SubPins.Num()) // A split one: each of its parts on its own
	{
		auto Part = [&](const TCHAR* Name)
		{
			const FString End = FString(TEXT("_")) + Name;
			const UEdGraphPin* const* Sub = Pin->SubPins.FindByPredicate([&End](const UEdGraphPin* One) { return One->PinName.ToString().EndsWith(End); });
			return Sub ? In(*Sub) : FString(TEXT("0"));
		};
		const FString Type = TypeName(Pin->PinType);
		if (Type == TEXT("FVector")) return FString::Printf(TEXT("FVector(%s, %s, %s)"), *Part(TEXT("X")), *Part(TEXT("Y")), *Part(TEXT("Z")));
		if (Type == TEXT("FVector2D")) return FString::Printf(TEXT("FVector2D(%s, %s)"), *Part(TEXT("X")), *Part(TEXT("Y")));
		if (Type == TEXT("FRotator")) return FString::Printf(TEXT("FRotator(%s, %s, %s)"), *Part(TEXT("Pitch")), *Part(TEXT("Yaw")), *Part(TEXT("Roll")));
		if (Type == TEXT("FIntPoint")) return FString::Printf(TEXT("FIntPoint(%s, %s)"), *Part(TEXT("X")), *Part(TEXT("Y")));
		if (Type == TEXT("FIntVector")) return FString::Printf(TEXT("FIntVector(%s, %s, %s)"), *Part(TEXT("X")), *Part(TEXT("Y")), *Part(TEXT("Z")));
		if (Type == TEXT("FVector4")) return FString::Printf(TEXT("FVector4(%s, %s, %s, %s)"), *Part(TEXT("X")), *Part(TEXT("Y")), *Part(TEXT("Z")), *Part(TEXT("W")));
		return Fail(Pin->GetOwningNode(), FString::Printf(TEXT("'%s' can't be split in a simulated graph. Right-click it and choose Recombine Struct Pin."), *Pin->GetDisplayName().ToString()));
	}
	return Literal(Pin->GetOwningNode(), Pin->PinType, Pin->DefaultValue, Pin->DefaultObject, Pin->GetDisplayName().ToString());
}

// The parts of what Unreal exported in parentheses, "(1,(2, 3),"a,b")": 1, (2, 3), "a,b"
static TArray<FString> Exported(const FString& Said)
{
	TArray<FString> Parts;
	FString Inside = Said.TrimStartAndEnd();
	if (Inside.StartsWith(TEXT("(")) && Inside.EndsWith(TEXT(")")))
	{
		Inside = Inside.Mid(1, Inside.Len() - 2);
	}
	int32 Depth = 0, From = 0;
	bool bQuoted = false;
	for (int32 i = 0; i <= Inside.Len(); i++)
	{
		const TCHAR C = i < Inside.Len() ? Inside[i] : TEXT(',');
		if (bQuoted)
		{
			if (C == TEXT('\\')) i++;
			else if (C == TEXT('"')) bQuoted = false;
			continue;
		}
		if (C == TEXT('"')) bQuoted = true;
		else if (C == TEXT('(')) Depth++;
		else if (C == TEXT(')')) Depth--;
		else if (C == TEXT(',') && Depth == 0)
		{
			const FString Part = Inside.Mid(From, i - From).TrimStartAndEnd();
			if (!Part.IsEmpty() || i < Inside.Len()) Parts.Add(Part);
			From = i + 1;
		}
	}
	return Parts;
}

// "a \"b\"" as Unreal exports text: a "b"
static FString Unquoted(const FString& Said)
{
	if (Said.Len() < 2 || !Said.StartsWith(TEXT("\"")) || !Said.EndsWith(TEXT("\"")))
	{
		return Said;
	}
	FString Text;
	for (int32 i = 1; i < Said.Len() - 1; i++)
	{
		if (Said[i] == TEXT('\\') && i + 1 < Said.Len() - 1) i++;
		Text.AppendChar(Said[i]);
	}
	return Text;
}

FString FPurrGraphWriter::Literal(const UEdGraphNode* Node, const FEdGraphPinType& Is, const FString& Said, const UObject* Object, const FString& Called)
{
	const FName Kind = Is.PinCategory;
	const FString Type = TypeName(Is);
	if (Is.IsContainer() && !Type.IsEmpty())
	{
		if (Said.IsEmpty() || Said == TEXT("()"))
		{
			return Type + TEXT("()");
		}
		// As Unreal writes what it starts with: (1,2,3), ("a","b"), (("a", 1),("b", 2))
		FEdGraphPinType Item = Is, Value;
		Item.ContainerType = EPinContainerType::None;
		Value.PinCategory = Is.PinValueType.TerminalCategory;
		Value.PinSubCategory = Is.PinValueType.TerminalSubCategory;
		Value.PinSubCategoryObject = Is.PinValueType.TerminalSubCategoryObject;
		auto Plain = [](const FEdGraphPinType& One) { return One.PinCategory != S::PC_Struct && One.PinCategory != S::PC_Object && One.PinCategory != S::PC_Class; };
		if (!Plain(Item) || (Is.IsMap() && !Plain(Value)))
		{
			return Fail(Node, FString::Printf(TEXT("'%s' starts with items in a simulated graph when they are numbers, text or enums. Fill it with Add, or by a Make node."), *Called));
		}
		FString Items;
		for (const FString& One : Exported(Said))
		{
			const TArray<FString> Pair = Is.IsMap() ? Exported(One) : TArray<FString>{ One };
			if (Pair.Num() != (Is.IsMap() ? 2 : 1))
			{
				return Fail(Node, FString::Printf(TEXT("'%s' starts with '%s', which isn't a key and a value."), *Called, *One));
			}
			const FString Key = Literal(Node, Item, Unquoted(Pair[0]), nullptr, Called);
			Items += (Items.IsEmpty() ? FString() : FString(TEXT(", "))) + (Is.IsMap() ? TEXT("{") + Key + TEXT(", ") + Literal(Node, Value, Unquoted(Pair[1]), nullptr, Called) + TEXT("}") : Key);
		}
		return Type + TEXT("{") + Items + TEXT("}");
	}
	if (Kind == S::PC_Boolean) return Said.ToBool() ? TEXT("true") : TEXT("false");
	if (Kind == S::PC_Int || Kind == S::PC_Int64) return Said.IsEmpty() ? FString(TEXT("0")) : Said;
	if (Kind == S::PC_Real || Kind == S::PC_Float || Kind == S::PC_Double) return Number(Said) + (Type == TEXT("float") ? TEXT("f") : TEXT(""));
	if (Kind == S::PC_String) return Quoted(Said);
	if (Kind == S::PC_Byte || Kind == S::PC_Enum)
	{
		const UEnum* Enum = Cast<UEnum>(Is.PinSubCategoryObject.Get());
		if (!Enum) return Said.IsEmpty() ? FString(TEXT("0")) : Said;
		if (!Type.IsEmpty()) return Type + TEXT("::") + (Said.IsEmpty() ? Enum->GetNameStringByIndex(0) : Said);
	}
	if (Kind == S::PC_Object && IsAction(Is))
	{
		return Object ? Quoted(Object->GetPathName()) : Fail(Node, FString::Printf(TEXT("Choose the Input Action to read in '%s'."), *Called));
	}
	if (Kind == S::PC_Object && !Object) return TEXT("nullptr");
	if (Kind == S::PC_Class)
	{
		const UClass* Class = Cast<UClass>(Object);
		if (!Class) return TEXT("nullptr");
		if (Purr::IsSimulated(Class)) return NameOf(Class) + TEXT("::StaticClass()");
	}
	if (Kind == S::PC_Struct)
	{
		TArray<FString> Parts;
		Said.ParseIntoArray(Parts, TEXT(","));
		auto Part = [&](int32 i) { return Number(Parts.IsValidIndex(i) ? Parts[i].TrimStartAndEnd() : FString()); };
		if (Type == TEXT("FVector")) return FString::Printf(TEXT("FVector(%s, %s, %s)"), *Part(0), *Part(1), *Part(2));
		if (Type == TEXT("FRotator")) return FString::Printf(TEXT("FRotator(%s, %s, %s)"), *Part(0), *Part(1), *Part(2));
		if (Type == TEXT("FVector2D"))
		{
			FVector2D Pair = FVector2D::ZeroVector;
			Pair.InitFromString(Said);
			return FString::Printf(TEXT("FVector2D(%s, %s)"), *Number(FString::SanitizeFloat(Pair.X)), *Number(FString::SanitizeFloat(Pair.Y)));
		}
		auto Named = [&Said](const TCHAR* Axis) // (X=1,Y=2)
		{
			FString Value;
			return FParse::Value(*Said, Axis, Value) ? Value : FString(TEXT("0"));
		};
		if (Type == TEXT("FIntPoint") && Said.Contains(TEXT("="))) return FString::Printf(TEXT("FIntPoint(%s, %s)"), *Named(TEXT("X=")), *Named(TEXT("Y=")));
		if (Type == TEXT("FIntVector") && Said.Contains(TEXT("="))) return FString::Printf(TEXT("FIntVector(%s, %s, %s)"), *Named(TEXT("X=")), *Named(TEXT("Y=")), *Named(TEXT("Z=")));
		if (Type == TEXT("FVector4") && Said.Contains(TEXT("=")))
		{
			return FString::Printf(TEXT("FVector4(%s, %s, %s, %s)"), *Number(Named(TEXT("X="))), *Number(Named(TEXT("Y="))), *Number(Named(TEXT("Z="))), *Number(Named(TEXT("W="))));
		}
		if (Type == TEXT("FKey")) return TEXT("EKeys::") + (Said.IsEmpty() ? FString(TEXT("None")) : Said);
		if (!Type.IsEmpty() && (Said.IsEmpty() || Said == TEXT("()"))) return Type + TEXT("()");
	}
	return Fail(Node, FString::Printf(TEXT("The match can't take what '%s' is set to. It takes numbers, text, vectors, rotators, the project's C++ enums and structs, and simulated Actors and their classes."), *Called));
}

// `(Target)->`, or nothing for this Actor's own
FString FPurrGraphWriter::On(const UEdGraphNode* Node)
{
	const UEdGraphPin* From = Past(Node->FindPin(S::PN_Self, EGPD_Input));
	return !From || Cast<UK2Node_Self>(From->GetOwningNode()) ? FString() : Wrapped(Out(From)) + TEXT("->");
}

FString FPurrGraphWriter::Variable(const UEdGraphNode* Node)
{
	const UK2Node_Variable* Is = CastChecked<UK2Node_Variable>(Node);
	const FString Name = Purr::CodeName(Is->GetVarNameString());
	if (Is->VariableReference.IsLocalScope())
	{
		if (bState)
		{
			return Fail(Node, FString::Printf(TEXT("%s is the function's, and a state's pin runs in a method of its own. Use a variable of the Blueprint's."), *Is->GetVarNameString()));
		}
		return Name;
	}
	const UClass* Of = Is->GetVariableSourceClass();
	if (Of && Of->IsChildOf(UPurrWheelComponent::StaticClass()))
	{
		return Fail(Node, FString::Printf(TEXT("%s is what Details gives a wheel, which the match made it with. Read what it is now with the wheel's own Get node, like Get Wheel Radius, and change it with its Set node."), *Is->GetVarNameString()));
	}
	if (!Purr::IsSimulated(Of))
	{
		return Fail(Node, FString::Printf(TEXT("%s is %s's, which the match doesn't have. A simulated graph uses the variables of simulated Actors and their simulated components."), *Is->GetVarNameString(), *GetNameSafe(Of)));
	}
	NameOf(Of);
	return On(Node) + Name;
}

FString FPurrGraphWriter::Out(const UEdGraphPin* Pin)
{
	const UEdGraphNode* Node = Pin->GetOwningNode();
	if (const FString* Had = Kept.Find(Pin))
	{
		return Use(*Had, Pin);
	}
	if (Pin->ParentPin) // One part of a split one: Location_X
	{
		FString Part = Pin->PinName.ToString();
		Part.RemoveFromStart(Pin->ParentPin->PinName.ToString() + TEXT("_"));
		return Wrapped(Out(Pin->ParentPin)) + TEXT(".") + Part;
	}
	if (Cast<UK2Node_Self>(Node)) return TEXT("this");
	if (Cast<UK2Node_VariableSet>(Node) || (Cast<UK2Node_VariableGet>(Node) && !Node->FindPin(S::PN_Then))) return Variable(Node);
	if (bState && !Ran.Contains(Node) && Node->Pins.ContainsByPredicate([](const UEdGraphPin* Each) { return IsExec(Each); }))
	{
		// A node of the graph the State Machine node is in, which this state's own method hasn't
		return Fail(Node, FString::Printf(TEXT("A state's pin runs in a method of its own, which doesn't have '%s'. Set a variable to it before the State Machine node, and read that."), *Pin->GetDisplayName().ToString()));
	}
	if (const UK2Node_MatchEvent* Is = Cast<UK2Node_MatchEvent>(Node); Is && Is->Hears == EMatchHeard::Input && Current != 0)
	{
		return Fail(Node, TEXT("What's after a Delay runs in a later tick, which has an input of its own. Set a variable to the part of Input you need before the Delay, and read the variable after it."));
	}
	if (Cast<UK2Node_Event>(Node) || Cast<UK2Node_MatchEvent>(Node) || Cast<UK2Node_FunctionEntry>(Node)) return Use(Purr::CodeName(Pin->PinName.ToString()), Pin);
	if (const UK2Node_CallFunction* Is = Cast<UK2Node_CallFunction>(Node))
	{
		if (!Is->IsNodePure())
		{
			return Keep(Pin);
		}
		const FName Name = Is->FunctionReference.GetMemberName();
		if (Name == TEXT("BreakVector") || Name == TEXT("BreakVector2D") || Name == TEXT("BreakVector4"))
		{
			return Wrapped(In(Node, TEXT("InVec"))) + TEXT(".") + Pin->PinName.ToString();
		}
		if (Name == TEXT("BreakRotator"))
		{
			return Wrapped(In(Node, TEXT("InRot"))) + TEXT(".") + Pin->PinName.ToString();
		}
		if (Name == TEXT("Array_Get"))
		{
			return In(Node, TEXT("TargetArray")) + TEXT("[") + In(Node, TEXT("Index")) + TEXT("]");
		}
		if (Name == TEXT("Map_Find") && Pin->PinName == TEXT("Value"))
		{
			return In(Node, TEXT("TargetMap")) + TEXT(".FindRef(") + In(Node, TEXT("Key")) + TEXT(")");
		}
		if (Name == TEXT("BreakHitResult"))
		{
			static const TSet<FString> Says = { TEXT("bBlockingHit"), TEXT("Time"), TEXT("Distance"), TEXT("Location"), TEXT("ImpactPoint"), TEXT("ImpactNormal") };
			const FString Part = Pin->PinName.ToString(), Hit = Wrapped(In(Node, TEXT("Hit")));
			if (Part == TEXT("HitActor")) return Hit + TEXT(".GetActor()");
			return Says.Contains(Part) ? Hit + TEXT(".") + Part
				: Fail(Node, FString::Printf(TEXT("The match's trace doesn't say '%s'. It says Blocking Hit, Time, Distance, Location, Impact Point, Impact Normal and Hit Actor."), *Pin->GetDisplayName().ToString()));
		}
		const UFunction* Function = Is->GetTargetFunction();
		const UClass* Of = Function ? Function->GetOwnerClass()->GetAuthoritativeClass() : nullptr;
		if (Of && Of != ASimulatedActor::StaticClass() && Of != USimulatedComponent::StaticClass() && Purr::IsSimulated(Of)
			&& Pin != Given(Is) && Pin->PinName != S::PN_ReturnValue)
		{
			// A pure call with more than one output, a const C++ method's: run once for what reads it, as Blueprint does,
			// each output a local of its own, made again where it's read again
			Put(Node, Call(Is) + TEXT(";"));
			const FString Got = Kept.FindRef(Pin);
			for (const UEdGraphPin* One : Node->Pins)
			{
				Kept.Remove(One);
			}
			return Got.IsEmpty() ? Fail(Node, FString::Printf(TEXT("A simulated graph can't have its '%s'."), *Pin->GetDisplayName().ToString())) : Use(Got, Pin);
		}
		return Call(Is);
	}
	if (const UK2Node_DynamicCast* Is = Cast<UK2Node_DynamicCast>(Node))
	{
		if (!Is->IsNodePure())
		{
			return Keep(Pin);
		}
		if (Purr::IsSimulated(Is->TargetType))
		{
			return TEXT("Cast<") + NameOf(Is->TargetType) + TEXT(">(") + In(Is->GetCastSourcePin()) + TEXT(")");
		}
		return Fail(Node, TEXT("A simulated graph casts to the classes of simulated Actors and their simulated components."));
	}
	if (const UK2Node_GetArrayItem* Is = Cast<UK2Node_GetArrayItem>(Node))
	{
		return In(Is->GetTargetArrayPin()) + TEXT("[") + In(Node->Pins[1]) + TEXT("]");
	}
	if (Cast<UK2Node_EnumLiteral>(Node)) return In(Node, UK2Node_EnumLiteral::GetEnumInputPinName());
	if (const UK2Node_EnumEquality* Is = Cast<UK2Node_EnumEquality>(Node))
	{
		return FString::Printf(TEXT("(%s %s %s)"), *In(Is->GetInput1Pin()), Cast<UK2Node_EnumInequality>(Node) ? TEXT("!=") : TEXT("=="), *In(Is->GetInput2Pin()));
	}
	if (const UEdGraphPin* Index = Cast<UK2Node_Select>(Node) ? Node->FindPin(TEXT("Index")) : nullptr; Index && Index->PinType.PinCategory == S::PC_Boolean)
	{
		return FString::Printf(TEXT("(%s ? %s : %s)"), *In(Index), *In(Node, TEXT("Option 1")), *In(Node, TEXT("Option 0")));
	}
	if (const UEdGraphPin* Index = Cast<UK2Node_Select>(Node) ? Node->FindPin(TEXT("Index")) : nullptr)
	{
		// By a number or an enum: each option compared with the Index in turn, and what Unreal gives past them last
		const FString At = In(Index);
		if (At.Contains(TEXT("Match::")))
		{
			return Fail(Node, TEXT("A Select by a number reads its Index once for each option here. Set a variable to what Index is wired to, and wire that."));
		}
		const UEnum* Enum = Cast<UEnum>(Index->PinType.PinSubCategoryObject.Get());
		const FString Type = Enum ? TypeName(Index->PinType) : FString();
		TArray<const UEdGraphPin*> Options;
		for (const UEdGraphPin* One : Node->Pins)
		{
			if (One->Direction == EGPD_Input && One != Index && !IsExec(One) && !One->ParentPin)
			{
				Options.Add(One);
			}
		}
		if (Options.IsEmpty())
		{
			return Fail(Node, TEXT("A Select needs an option."));
		}
		// Past them Unreal's gives the type's default, warning in its log
		const FName Kind = Pin->PinType.PinCategory;
		FString Picked = Kind == S::PC_Boolean ? TEXT("false")
			: Kind == S::PC_Int || Kind == S::PC_Int64 || (Kind == S::PC_Byte && !Pin->PinType.PinSubCategoryObject.IsValid()) || Kind == S::PC_Real ? TEXT("0")
			: Kind == S::PC_String ? TEXT("FString()")
			: Pin->PinType.PinSubCategoryObject == TBaseStructure<FVector>::Get() ? TEXT("FVector::ZeroVector")
			: Pin->PinType.PinSubCategoryObject == TBaseStructure<FRotator>::Get() ? TEXT("FRotator::ZeroRotator")
			: FString();
		// One that gives an enum: its entry of 0, Unreal's default. The options say which enum where the pin doesn't
		const UEdGraphPin* Typed = Cast<UEnum>(Pin->PinType.PinSubCategoryObject.Get()) ? Pin : Options[0];
		const UEnum* Gives = Cast<UEnum>(Typed->PinType.PinSubCategoryObject.Get());
		if ((Kind == S::PC_Byte && Gives) || Kind == S::PC_Enum)
		{
			Picked = Gives && Gives->IsValidEnumValue(0) && !TypeName(Typed->PinType).IsEmpty() ? TypeName(Typed->PinType) + TEXT("::") + Gives->GetNameStringByValue(0) : FString();
		}
		if (Picked.IsEmpty())
		{
			return Fail(Node, TEXT("A Select by a number or an enum picks a number, a bool, text, a vector, a rotator or an enum that has an entry of 0 in a simulated graph. Use a Branch for others."));
		}
		for (int32 k = Options.Num() - 1; k >= 0; k--)
		{
			const FString Case = Enum ? Type + TEXT("::") + Options[k]->PinName.ToString() : FString::FromInt(k);
			Picked = FString::Printf(TEXT("(%s == %s ? %s : %s)"), *At, *Case, *In(Options[k]), *Picked);
		}
		return Picked;
	}
	const bool bStruct = Cast<UK2Node_MakeStruct>(Node) != nullptr;
	const FString Type = TypeName(Pin->PinType);
	if (const UK2Node_MakeMap* Is = Cast<UK2Node_MakeMap>(Node); Is && !Type.IsEmpty())
	{
		TArray<UEdGraphPin*> Keys, Values;
		TArray<FString> Pairs;
		Is->GetKeyAndValuePins(Keys, Values);
		for (int32 i = 0; i < Keys.Num(); i++)
		{
			Pairs.Add(TEXT("{") + In(Keys[i]) + TEXT(", ") + In(Values[i]) + TEXT("}"));
		}
		return Type + TEXT("{") + FString::Join(Pairs, TEXT(", ")) + TEXT("}");
	}
	if ((bStruct || Cast<UK2Node_MakeArray>(Node) || Cast<UK2Node_MakeSet>(Node)) && !Type.IsEmpty())
	{
		const bool bNamed = bStruct && !Purr::IsMath(Cast<UScriptStruct>(Pin->PinType.PinSubCategoryObject.Get())); // FIntPoint{1, 2} has no names in C++
		FString Items;
		for (const UEdGraphPin* One : Node->Pins)
		{
			if (One->Direction == EGPD_Input && !IsExec(One) && !One->ParentPin)
			{
				Items += (Items.IsEmpty() ? FString() : FString(TEXT(", "))) + (bNamed ? TEXT(".") + One->PinName.ToString() + TEXT(" = ") : FString()) + In(One);
			}
		}
		return Type + (bStruct && !bNamed ? TEXT("(") + Items + TEXT(")") : TEXT("{") + Items + TEXT("}"));
	}
	if (Cast<UK2Node_BreakStruct>(Node))
	{
		for (const UEdGraphPin* One : Node->Pins)
		{
			if (One->Direction == EGPD_Input && !IsExec(One))
			{
				return Wrapped(In(One)) + TEXT(".") + Pin->PinName.ToString();
			}
		}
	}
	return CantUse(Node);
}

FString FPurrGraphWriter::CantUse(const UEdGraphNode* Node)
{
	const FString Name = Node->GetClass()->GetName();
	return Fail(Node, Name.Contains(TEXT("SpawnActor")) ? TEXT("Spawn with Match Spawn, so every machine has it.")
		: Name.Contains(TEXT("Timeline")) ? TEXT("A Timeline plays in this machine's time. In the match, wait with Delay, and for a value that changes over time work it out from Match Time, or count ticks in a variable.")
		: TEXT("A simulated graph can't use this node. It has variables, math, flow, the nodes of Cheetah > Match and Cheetah > Input, and functions of simulated Actors. What this machine alone shows or plays goes in Event Tick."));
}

// What a call gives: its return value, or the one output a Blueprint's function has
const UEdGraphPin* FPurrGraphWriter::Given(const UK2Node_CallFunction* Node)
{
	if (const UEdGraphPin* Return = Node->FindPin(S::PN_ReturnValue, EGPD_Output))
	{
		return Return;
	}
	const UFunction* Function = Node->GetTargetFunction();
	const bool bDrawn = Function && !Function->HasAnyFunctionFlags(FUNC_Native);
	const UEdGraphPin* First = nullptr;
	int32 Count = 0;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction == EGPD_Output && !IsExec(Pin) && !Pin->ParentPin)
		{
			First = First ? First : Pin;
			Count++;
		}
	}
	return bDrawn && Count == 1 ? First : nullptr; // With more, each is a variable the call sets
}

// A call as what it gives, or does
FString FPurrGraphWriter::Call(const UK2Node_CallFunction* Node)
{
	const UFunction* Function = Node->GetTargetFunction();
	if (!Function)
	{
		return Fail(Node, TEXT("Its function isn't there any more. Right-click it and choose Refresh Nodes, or delete it."));
	}
	if (Cast<UK2Node_CallParentFunction>(Node))
	{
		const UClass* Base = Function->GetOwnerClass();
		if (!Function->HasAllFunctionFlags(FUNC_BlueprintEvent | FUNC_Native) || !Base->HasAnyClassFlags(CLASS_Native) || !Purr::IsSimulated(Base))
		{
			return Fail(Node, TEXT("In the match, what the parent does runs by itself, just before this. Delete this node."));
		}
		// A C++ native event's own body, as C++ calls it, which purr reads as the base's method (compiler/unreal/lex.c)
		TArray<FString> Args;
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			const UEdGraphPin* Pin = Node->FindPin(It->GetFName());
			if (!It->HasAnyPropertyFlags(CPF_ReturnParm | CPF_OutParm) && Pin && Pin->Direction == EGPD_Input)
			{
				Args.Add(In(Pin));
			}
		}
		return TEXT("Super::") + Purr::CodeName(Function->GetName()) + TEXT("_Implementation(") + FString::Join(Args, TEXT(", ")) + TEXT(")");
	}
	const UClass* Of = Function->GetOwnerClass()->GetAuthoritativeClass();
	const FName Name = Function->GetFName();
	if (Of == UPurrMatchNodes::StaticClass() && (Name == TEXT("RestartStateMachine") || Name == TEXT("TicksInState")))
	{
		return MachineCall(Node);
	}
	const bool bLibrary = Of == UKismetMathLibrary::StaticClass() || Of == UKismetStringLibrary::StaticClass() || Of == UKismetSystemLibrary::StaticClass()
		|| Of == UKismetArrayLibrary::StaticClass() || IsMapOrSet(Of) || Of == UPurrMatchNodes::StaticClass() || Of == UPurrInputNodes::StaticClass();
	const bool bBody = Of == UPurrBodyComponent::StaticClass() || Of == UPurrWheelComponent::StaticClass();
	const bool bActor = Of == ASimulatedActor::StaticClass() || (Of->IsChildOf(AActor::StaticClass()) && !Of->IsChildOf(ASimulatedActor::StaticClass()));
	const bool bPart = Of == UActorComponent::StaticClass() && Name == TEXT("GetOwner");
	const bool bOwn = !bActor && Of != USimulatedComponent::StaticClass() && Purr::IsSimulated(Of);
	if (bActor && Name == TEXT("GetComponentByClass"))
	{
		const UEdGraphPin* Pin = Node->FindPin(TEXT("ComponentClass"));
		const UClass* Class = Pin && Pin->LinkedTo.IsEmpty() ? Cast<UClass>(Pin->DefaultObject) : nullptr;
		if (!Class || (!Class->IsChildOf(UPurrBodyComponent::StaticClass()) && Class != UPurrWheelComponent::StaticClass() && !Purr::IsSimulated(Class)))
		{
			return Fail(Node, TEXT("Choose a simulated component's class in 'Component Class', or Purr Body or Purr Wheel: the match has no other components."));
		}
		return On(Node) + TEXT("FindComponentByClass<") + (Purr::IsSimulated(Class) ? NameOf(Class) : FString(Class == UPurrWheelComponent::StaticClass() ? TEXT("UPurrWheelComponent") : TEXT("UPurrBodyComponent"))) + TEXT(">()");
	}
	if (bActor && Name == TEXT("K2_GetComponentsByClass"))
	{
		const UEdGraphPin* Pin = Node->FindPin(TEXT("ComponentClass"));
		const UEdGraphPin* Gives = Node->GetReturnValuePin();
		if (!Pin || !Gives || Pin->LinkedTo.Num() || Pin->DefaultObject != UPurrWheelComponent::StaticClass())
		{
			return Fail(Node, TEXT("Choose Purr Wheel in 'Component Class': an Actor of the match has several of those, and one of any other. Get Component by Class gives that one."));
		}
		const FString Found = Keep(Gives);
		Put(Node, On(Node) + TEXT("GetComponents(") + Found + TEXT(");"));
		if (Node->IsNodePure())
		{
			Kept.Remove(Gives); // Asked again where it's read again
		}
		return Found;
	}
	const UEdGraphPin* Target = Past(Node->FindPin(S::PN_Self, EGPD_Input));
	const UClass* Aims = Target ? Cast<UClass>(Target->PinType.PinSubCategoryObject.Get()) : nullptr;
	if (Aims && Aims->IsChildOf(UPurrWheelComponent::StaticClass()) && !bBody && !bPart)
	{
		if (Name == TEXT("K2_GetComponentLocation")) return On(Node) + TEXT("GetComponentLocation()");
		if (Name == TEXT("K2_GetComponentRotation")) return On(Node) + TEXT("GetComponentRotation()");
		return Fail(Node, TEXT("The match moves a wheel by itself, on its suspension. Read where it is with Get World Location and Get World Rotation, move where it rests with Set Rest Location, and turn it on and off with Set Wheel Enabled."));
	}
	const TCHAR* Sign = bLibrary ? Purr::OperatorOf(Name.ToString()) : nullptr;
	const TCHAR* Form = bLibrary ? Purr::LibraryForm(Name) : bActor ? Purr::ActorForm(Name) : bPart ? TEXT("GetOwner()") : nullptr;
	if (Sign)
	{
		FString Whole;
		for (const UEdGraphPin* Pin : Node->Pins) // Add Pin gives them as many as are wanted
		{
			if (Pin->Direction == EGPD_Input && !IsExec(Pin) && !Pin->ParentPin && (!Pin->bHidden || Pin->SubPins.Num()) && Pin->PinName != S::PN_Self)
			{
				const FString One = In(Pin);
				Whole = Whole.IsEmpty() ? One : FString::Printf(TEXT("(%s %s %s)"), *Whole, Sign, *One);
			}
		}
		return Whole;
	}
	if (!Form && IsMapOrSet(Of))
	{
		return Fail(Node, TEXT("The match's maps and sets have no places by number. Go through one with For Each Loop, or take an array of it with Keys, Values or To Array."));
	}
	if (!Form && !bOwn && !bBody)
	{
		const FString Said = Name.ToString();
		return Fail(Node, Of == UPurrInputNodes::StaticClass() ? TEXT("This machine sets its player's input: put Set Input in Event Tick, or after an input event. A simulated graph reads it from the Simulated Tick node that has the struct's name.")
			: Said.Contains(TEXT("SpawnActor")) ? TEXT("Spawn with Match Spawn, so every machine has it.")
			: Said.Contains(TEXT("Timer")) ? TEXT("The match has no timers. Use Delay, and for one that repeats wire what comes after it back to it.")
			: Said.Contains(TEXT("TimeDilation")) || Said == TEXT("SetGamePaused") ? TEXT("That's this machine's alone. Use Match Set Time Scale, which slows the match down on every machine: 0 pauses it and 1 is its normal speed.")
			: Said == TEXT("MatchMeshGetTriangles") ? TEXT("It's the order Unreal draws them in, for Event Tick and this machine's own events. In the match they're the mesh's Indices.")
			: Said.StartsWith(TEXT("Random")) ? TEXT("Each machine would roll its own. Use Match Random Integer or Match Random Float.")
			: bLibrary ? TEXT("The match has no such function yet. Work it out with the simpler math nodes.")
			: TEXT("A simulated graph can't call it: only this machine would. Set a variable here, and do this in Event Tick by what the variable says."));
	}

	TArray<FString> Takes;
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		const UEdGraphPin* Pin = Node->FindPin(It->GetFName());
		if (bOwn && !Form && Pin && Pin->Direction == EGPD_Output && !It->HasAnyPropertyFlags(CPF_ReturnParm) && Pin != Given(Node))
		{
			// An output of the project's own function, by reference: the call sets a local that holds it
			Takes.Add(Keep(Pin)); // A pure one's is run as a line of its own just before what reads it: Out
			continue;
		}
		if (It->HasAnyPropertyFlags(CPF_ReturnParm) || (Pin && Pin->Direction == EGPD_Output))
		{
			if (Pin && Pin->LinkedTo.Num() && Pin != Given(Node))
			{
				return Fail(Node, FString::Printf(TEXT("A simulated graph can't have its '%s'."), *Pin->GetDisplayName().ToString()));
			}
			continue;
		}
		// What its form doesn't name isn't asked for, like bSweep
		const bool bNamed = !Form || FString(Form).Contains(FString::Printf(TEXT("{%d}"), Takes.Num()));
		if (Form && Pin && FString(Form).Contains(FString::Printf(TEXT("<{%d}>"), Takes.Num()))) // A class the build reads, as C++ has it in <>
		{
			const UClass* Class = Pin->LinkedTo.Num() ? nullptr : Cast<UClass>(Pin->DefaultObject);
			if (!Class || !Purr::IsSimulated(Class))
			{
				return Fail(Node, FString::Printf(TEXT("Choose the simulated component's class in '%s' on the node, with no wire to it: the match's build reads it."), *Pin->GetDisplayName().ToString()));
			}
			Takes.Add(NameOf(Class));
			continue;
		}
		const bool bThis = Pin && !Past(Pin) && Function->GetMetaData(FBlueprintMetadata::MD_DefaultToSelf) == It->GetName();
		Takes.Add(bThis ? FString(TEXT("this")) : Pin && bNamed ? In(Pin) : FString());
	}
	if (Form)
	{
		FString Whole; // Not FString::Format, which would read the braces of what it's given
		for (const TCHAR* At = Form; *At; At++)
		{
			const int32 Index = At[0] == '{' && FChar::IsDigit(At[1]) && At[2] == '}' ? At[1] - '0' : INDEX_NONE;
			if (Index == INDEX_NONE)
			{
				Whole += *At;
				continue;
			}
			Whole += Takes.IsValidIndex(Index) ? Takes[Index] : FString();
			At += 2;
		}
		return bActor || bPart ? On(Node) + Whole : Whole;
	}
	if (!bBody)
	{
		NameOf(Of);
		Owner.Need(Of, Name, Node);
	}
	return On(Node) + Purr::CodeName(Name.ToString()) + TEXT("(") + FString::Join(Takes, TEXT(", ")) + TEXT(")");
}
