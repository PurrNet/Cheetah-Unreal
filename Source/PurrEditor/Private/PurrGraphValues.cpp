// What the nodes of a simulated graph take and give, as expressions of simulated C++ (PurrGraphWriter.h)

#include "PurrGraphWriter.h"

#include "Algo/Find.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "Components/TimelineComponent.h"
#include "Curves/CurveBase.h"
#include "EdGraph/EdGraph.h"
#include "Engine/LevelStreaming.h"
#include "GameFramework/Pawn.h"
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
#include "K2Node_GetEnumeratorName.h"
#include "K2Node_GetEnumeratorNameAsString.h"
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
#include "K2Node_MatchResult.h"
#include "K2Node_SetFieldsInStruct.h"
#include "K2Node_TemporaryVariable.h"
#include "K2Node_Timeline.h"
#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Kismet/DataTableFunctionLibrary.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "NavAreas/NavArea.h"
#include "NavLinkCustomComponent.h"
#include "NavModifierComponent.h"
#include "Navigation/NavLinkProxy.h"
#include "NavigationSystem.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "PurrAnimator.h"
#include "PurrAssetRows.h"
#include "PurrBodies.h"
#include "PurrBody.h"
#include "PurrBuild.h"
#include "PurrCurves.h"
#include "PurrGraphForms.h"
#include "PurrNames.h"
#include "PurrNodes.h"
#include "PurrPacketNodes.h"
#include "PurrWheel.h"
#include "Simulated.h"
#include "SourceCodeNavigation.h"

using S = UEdGraphSchema_K2;

namespace
{
	const TCHAR* const OverAll = TEXT("In the match a Nav Modifier changes all the ground it's over, and has no Area Class to Replace. For some of that ground alone, have it over that alone.");
	const TCHAR* const StaysLinked = TEXT("A Nav Link Proxy's simple links stay as they were when paths were built. For one that changes, tick Smart Link Is Relevant on it and use Set Smart Link Enabled, or give an Actor links with Match Navigation Set Links.");
	const TCHAR* const GoesOn = TEXT("An Actor that comes to a link goes on by itself once it's across. Delete this node.");

	FString Number(const FString& Said)
	{
		const FString Out = Said.IsEmpty() ? FString(TEXT("0")) : Said;
		return Out.Contains(TEXT(".")) || Out.Contains(TEXT("e")) ? Out : Out + TEXT(".0");
	}

	// The match's own node for one of Unreal's, by the names both have in the graph: Match Line Trace By Channel for Line Trace
	// By Channel. Nothing where it has none
	FString OwnNode(const UFunction* Function)
	{
		auto Called = [](const UFunction* One)
		{
			const FString Its = One->GetMetaData(FBlueprintMetadata::MD_DisplayName);
			return Its.IsEmpty() ? FName::NameToDisplayString(One->GetName(), false) : Its;
		};
		const FString Own = TEXT("Match ") + Called(Function);
		for (const UClass* Nodes : { UPurrMatchNodes::StaticClass(), UPurrInputNodes::StaticClass() })
		{
			for (TFieldIterator<UFunction> It(Nodes, EFieldIteratorFlags::ExcludeSuper); It; ++It)
			{
				if (Called(*It) == Own)
				{
					return Own;
				}
			}
		}
		return FString();
	}

	// ...and for one that gives a time
	const TCHAR* OwnTime(const FString& Name)
	{
		return Name == TEXT("GetWorldDeltaSeconds") ? TEXT("Match Delta Time")
			: Name == TEXT("GetFrameCount") ? TEXT("Match Tick")
			: Name == TEXT("GetRealTimeSeconds") ? TEXT("Match Unscaled Time")
			: Name == TEXT("GetGameTimeInSeconds") || Name == TEXT("GetTimeSeconds") || Name == TEXT("GetUnpausedTimeSeconds") ? TEXT("Match Time") : nullptr;
	}
}

// purr gives a spawned Actor what the lines after it set by its name alone, so a name stays one
FString FPurrGraphWriter::Wrapped(const FString& Value)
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

const UEdGraphPin* FPurrGraphWriter::Past(const UEdGraphPin* Pin)
{
	const UEdGraphPin* From = Pin && Pin->LinkedTo.Num() ? Pin->LinkedTo[0] : nullptr;
	while (const UK2Node_Knot* Knot = From ? Cast<UK2Node_Knot>(From->GetOwningNode()) : nullptr)
	{
		const UEdGraphPin* Other = From->Direction == EGPD_Output ? Knot->GetInputPin() : Knot->GetOutputPin();
		From = Other && Other->LinkedTo.Num() ? Other->LinkedTo[0] : nullptr;
	}
	if (const UEdGraphPin* On = Through(From))
	{
		const UEdGraphPin* Its = Past(On);
		return Its || IsExec(From) ? Its : From; // With no wire there it's what the pin is set to, which Out reads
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
	else if (Kind == S::PC_Name) Is = TEXT("FName");
	else if (Kind == S::PC_Byte || Kind == S::PC_Enum)
	{
		const UEnum* Enum = Cast<UEnum>(Of);
		Is = Enum ? NameOf(*Enum) : FString(TEXT("uint8"));
	}
	else if (Kind == S::PC_Struct)
	{
		const UScriptStruct* Struct = Cast<UScriptStruct>(Of);
		Is = Struct ? NameOf(*Struct) : FString();
	}
	else if (Kind == S::PC_Object || Kind == S::PC_Class)
	{
		const UClass* Class = Cast<UClass>(Of);
		if (Kind == S::PC_Class && Class == AActor::StaticClass())
		{
			Class = ASimulatedActor::StaticClass(); // The match makes no others
		}
		if (Class && Kind == S::PC_Object && Class->IsChildOf(ANavLinkProxy::StaticClass()))
		{
			Is = TEXT("ANavLinkProxy*"); // Whose smart link it has too (compiler/unreal/links.inc)
		}
		else if (Class && Kind == S::PC_Object && Class->IsChildOf(AActor::StaticClass()) && !Purr::IsSimulated(Class))
		{
			Is = TEXT("AActor*"); // All the match has of any whose class isn't simulated (compiler/unreal/plain.inc)
		}
		else if (Purr::IsSimulated(Class))
		{
			const FString Name = Purr::CodeName(*const_cast<UClass*>(Class)->GetAuthoritativeClass());
			Is = Kind == S::PC_Object ? Name + TEXT("*") : TEXT("TSubclassOf<") + Name + TEXT(">");
		}
		else if (Purr::IsAsset(Class) && Kind == S::PC_Object)
		{
			Is = Purr::CodeName(*const_cast<UClass*>(Class)->GetAuthoritativeClass()) + TEXT("*");
		}
		else if (Purr::IsPointedAt(Class) && Kind == S::PC_Object)
		{
			Is = TEXT("UPurrWheelComponent*"); // Whatever class of the project's gives it its settings
		}
		else if (Class && Class->IsChildOf(UPhysicsConstraintComponent::StaticClass()) && Kind == S::PC_Object)
		{
			Is = TEXT("UPhysicsConstraintComponent*");
		}
		else if (Class && Class->IsChildOf(USceneComponent::StaticClass()) && Kind == S::PC_Object)
		{
			Is = FString(FPurrBodies::TypeOf(Class)) + TEXT("*");
		}
		else if (Class && Class->IsChildOf(UNavModifierComponent::StaticClass()) && Kind == S::PC_Object)
		{
			Is = TEXT("UNavModifierComponent*");
		}
		else if (Class && Class->IsChildOf(UNavLinkCustomComponent::StaticClass()) && Kind == S::PC_Object)
		{
			Is = TEXT("UNavLinkCustomComponent*");
		}
		else if (Class && Class->IsChildOf(UNavAreaBase::StaticClass()) && Kind == S::PC_Class)
		{
			Is = TEXT("TSubclassOf<UNavArea>");
		}
	}
	else if (Kind == S::PC_Interface && IsFace(Cast<UClass>(Of)))
	{
		Is = TEXT("TScriptInterface<") + NameOfFace(Cast<UClass>(Of)) + TEXT(">");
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
		const FString Is = Out(From);
		const FEdGraphPinType& Has = From->PinType;
		if (Pin->PinType.IsArray() && Pin->PinType.PinCategory == S::PC_Real && Has.PinCategory == S::PC_Real && Pin->PinType.PinSubCategory != Has.PinSubCategory)
		{
			// A Blueprint's array of floats has 64 bits for each, and C++'s 32: each is made the other, as Blueprint does
			const FString All = FString::Printf(TEXT("All%d"), ++Made), One = FString::Printf(TEXT("Item%d"), Made), Type = TypeName(Pin->PinType);
			const UEdGraphNode* Node = Pin->GetOwningNode();
			Put(Node, FString::Printf(TEXT("%s %s;"), *Type, *All));
			Put(Node, FString::Printf(TEXT("for (const auto& %s : %s)"), *One, *Is));
			Put(Node, TEXT("{"));
			Depth++;
			Put(Node, FString::Printf(TEXT("%s.Add(static_cast<%s>(%s));"), *All, Type == TEXT("TArray<float>") ? TEXT("float") : TEXT("double"), *One));
			Depth--;
			Put(Node, TEXT("}"));
			return All;
		}
		return Has.PinCategory == S::PC_Interface && Pin->PinType.PinCategory == S::PC_Object ? Wrapped(Is) + TEXT(".GetObject()") : Is;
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
		if (Type == TEXT("FQuat")) return FString::Printf(TEXT("FQuat(%s, %s, %s, %s)"), *Part(TEXT("X")), *Part(TEXT("Y")), *Part(TEXT("Z")), *Part(TEXT("W")));
		if (Type == TEXT("FTransform")) return FString::Printf(TEXT("FTransform(%s, %s, %s)"), *Part(TEXT("Rotation")), *Part(TEXT("Location")), *Part(TEXT("Scale")));
		if (const UScriptStruct* Struct = Cast<UScriptStruct>(Pin->PinType.PinSubCategoryObject.Get()); Struct && !Purr::IsMath(Struct) && !Type.IsEmpty())
		{
			return Make(Pin->GetOwningNode(), *Struct, Pin->SubPins, Pin->PinName.ToString() + TEXT("_"));
		}
		return Fail(Pin->GetOwningNode(), FString::Printf(TEXT("'%s' can't be split in a simulated graph. Right-click it and choose Recombine Struct Pin."), *Pin->GetDisplayName().ToString()));
	}
	return Literal(Pin->GetOwningNode(), Pin->PinType, Pin->DefaultValue, Pin->DefaultObject, Pin->GetDisplayName().ToString());
}

// One of the three an FTransform is broken into, as C++ asks it for it
static FString PlacePart(const FString& Part)
{
	return Part == TEXT("Rotation") ? TEXT("Rotator()") : Part == TEXT("Scale") ? TEXT("GetScale3D()") : TEXT("GetLocation()");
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

// ETimelineDirection::Type's is ETimelineDirection::Forward
FString FPurrGraphWriter::Entry(FString Type, const FString& Name)
{
	Type.RemoveFromEnd(TEXT("::Type"));
	return Type + TEXT("::") + Name;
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
		auto One = [&](const FEdGraphPinType& Type, const FString& Said)
		{
			const bool bObject = Type.PinCategory == S::PC_Object || Type.PinCategory == S::PC_Class;
			return Literal(Node, Type, bObject ? FString() : Unquoted(Said), bObject ? FSoftObjectPath(Unquoted(Said)).TryLoad() : nullptr, Called);
		};
		FString Items;
		for (const FString& Each : Exported(Said))
		{
			const TArray<FString> Pair = Is.IsMap() ? Exported(Each) : TArray<FString>{ Each };
			if (Pair.Num() != (Is.IsMap() ? 2 : 1))
			{
				return Fail(Node, FString::Printf(TEXT("'%s' starts with '%s', which isn't a key and a value."), *Called, *Each));
			}
			const FString Key = One(Item, Pair[0]);
			Items += (Items.IsEmpty() ? FString() : FString(TEXT(", "))) + (Is.IsMap() ? TEXT("{") + Key + TEXT(", ") + One(Value, Pair[1]) + TEXT("}") : Key);
		}
		return Type + TEXT("{") + Items + TEXT("}");
	}
	if (Kind == S::PC_Boolean) return Said.ToBool() ? TEXT("true") : TEXT("false");
	if (Kind == S::PC_Int || Kind == S::PC_Int64) return Said.IsEmpty() ? FString(TEXT("0")) : Said;
	if (Kind == S::PC_Real || Kind == S::PC_Float || Kind == S::PC_Double) return Number(Said) + (Type == TEXT("float") ? TEXT("f") : TEXT(""));
	if (Kind == S::PC_String) return Purr::Quoted(Said);
	if (Kind == S::PC_Name) return Purr::Quoted(Said == TEXT("None") ? FString() : Said);
	if (Kind == S::PC_Byte || Kind == S::PC_Enum)
	{
		const UEnum* Enum = Cast<UEnum>(Is.PinSubCategoryObject.Get());
		if (!Enum) return Said.IsEmpty() ? FString(TEXT("0")) : Said;
		if (!Type.IsEmpty()) return Entry(Type, Said.IsEmpty() ? Enum->GetNameStringByIndex(0) : Said);
	}
	if (Kind == S::PC_Object && IsAction(Is))
	{
		return Object ? Purr::Quoted(Object->GetPathName()) : Fail(Node, FString::Printf(TEXT("Choose the Input Action to read in '%s'."), *Called));
	}
	if (Kind == S::PC_Object && !Object) return TEXT("nullptr");
	if (const UCurveBase* Curve = Kind == S::PC_Object ? Cast<UCurveBase>(Object) : nullptr; Curve && FPurrCurve(Curve).bAsset)
	{
		return CurveNamed(*Curve);
	}
	if (Kind == S::PC_Object && Purr::IsAsset(Object->GetClass()))
	{
		const FString Row = FPurrAssetRows::RowOf(*Object);
		return Row.IsEmpty() ? Fail(Node, FString::Printf(TEXT("%s is part of %s and no asset of its own, so the match doesn't have it. Make it an asset in the Content Browser, and choose that one in '%s'."), *Object->GetName(), *GetNameSafe(Object->GetOuter()), *Called))
			: FString::Printf(TEXT("PurrAsset<%s>(TEXT(\"%s\"))"), *NameOf(Object->GetClass()), *Row); // compiler/unreal/lower.c knows it by the row
	}
	if (Kind == S::PC_Class)
	{
		const UClass* Class = Cast<UClass>(Object);
		if (!Class) return TEXT("nullptr");
		if (Purr::IsSimulated(Class)) return NameOf(Class) + TEXT("::StaticClass()");
		if (IsFace(Class)) return NameOfFace(Class, TEXT("U")) + TEXT("::StaticClass()");
		if (Class->IsChildOf<UNavAreaBase>()) return Purr::AreaName(*const_cast<UClass*>(Class)->GetAuthoritativeClass()) + TEXT("::StaticClass()");
	}
	if (Kind == S::PC_Struct)
	{
		const UScriptStruct* Struct = Cast<UScriptStruct>(Is.PinSubCategoryObject.Get());
		if (const FString All = Struct && !Type.IsEmpty() && Said.StartsWith(TEXT("(")) && Said != TEXT("()") ? Imported(Node, *Struct, Said, Called) : FString(); !All.IsEmpty())
		{
			return All;
		}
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
		if (Type == TEXT("FQuat") && Said.Contains(TEXT("=")))
		{
			return FString::Printf(TEXT("FQuat(%s, %s, %s, %s)"), *Number(Named(TEXT("X="))), *Number(Named(TEXT("Y="))), *Number(Named(TEXT("Z="))), *Number(Named(TEXT("W="))));
		}
		if (Type == TEXT("FTransform") && Said.Contains(TEXT("|"))) // 0,0,0|0,0,0|1,1,1: where, its pitch, yaw and roll, and its scale
		{
			Said.ParseIntoArray(Parts, TEXT("|"));
			auto Three = [&Parts](int32 i)
			{
				TArray<FString> Each;
				(Parts.IsValidIndex(i) ? Parts[i] : FString()).ParseIntoArray(Each, TEXT(","));
				auto One = [&Each](int32 k) { return Number(Each.IsValidIndex(k) ? Each[k].TrimStartAndEnd() : FString()); };
				return FString::Printf(TEXT("(%s, %s, %s)"), *One(0), *One(1), *One(2));
			};
			return TEXT("FTransform(FRotator") + Three(1) + TEXT(", FVector") + Three(0) + TEXT(", FVector") + Three(2) + TEXT(")");
		}
		if (Type == TEXT("FKey") && FKey(*Said).IsTouch()) return TEXT("EKeys::TouchKeys[ETouchIndex::") + Said + TEXT("]");
		if (Type == TEXT("FKey")) return TEXT("EKeys::") + (Said.IsEmpty() ? FString(TEXT("None")) : Said);
		const bool bNoPlayer = Type == TEXT("FPlayerID") && Said == TEXT("(Number=0)"); // As a pin and a structure made in the editor say it
		if (!Type.IsEmpty() && (bNoPlayer || Said.IsEmpty() || Said == TEXT("()"))) return Type + TEXT("()");
	}
	return Fail(Node, FString::Printf(TEXT("The match can't take what '%s' is set to. It takes numbers, text, vectors, rotators, the project's enums and structs, and simulated Actors and their classes."), *Called));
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
		if (bApart)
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
	if (Of && Of->IsChildOf(UPhysicsConstraintComponent::StaticClass()))
	{
		return Fail(Node, FString::Printf(TEXT("%s is what Details gives a constraint, which the match made it with. Change what it is now with the constraint's own nodes, like Set Angular Swing 1 Limit and Set Constrained Components."), *Is->GetVarNameString()));
	}
	const UEdGraphPin* Whose = Past(Node->FindPin(S::PN_Self, EGPD_Input));
	const UClass* Aims = Whose ? Cast<UClass>(Whose->PinType.PinSubCategoryObject.Get()) : nullptr;
	if (Cast<UK2Node_VariableGet>(Node) && Aims && Aims->IsChildOf(USceneComponent::StaticClass())) // Get Relative Location and the like
	{
		static const TMap<FName, const TCHAR*> Asks = { { "RelativeLocation", TEXT("GetRelativeLocation()") }, { "RelativeRotation", TEXT("GetRelativeRotation()") }, { "RelativeScale3D", TEXT("GetRelativeScale3D()") }, { "BoxExtent", TEXT("GetUnscaledBoxExtent()") }, { "SphereRadius", TEXT("GetUnscaledSphereRadius()") },
			{ "CapsuleRadius", TEXT("GetUnscaledCapsuleRadius()") }, { "CapsuleHalfHeight", TEXT("GetUnscaledCapsuleHalfHeight()") } };
		if (const TCHAR* const* Ask = Asks.Find(Is->GetVarName())) return On(Node) + *Ask;
	}
	if (Of && Of->IsChildOf(UNavModifierComponent::StaticClass())) // Get Area Class, or Get Area Class to Replace
	{
		return Name == TEXT("AreaClass") ? On(Node) + Name : Fail(Node, OverAll);
	}
	if (Of && ANavLinkProxy::StaticClass()->IsChildOf(Of) && Of->IsChildOf(ANavLinkProxy::StaticClass())) // Get Point Links
	{
		return Fail(Node, StaysLinked);
	}
	if (Of == AActor::StaticClass() && Is->GetVarName() == GET_MEMBER_NAME_CHECKED(AActor, Tags))
	{
		return On(Node) + Name;
	}
	if (!Purr::IsSimulated(Of) && !Purr::IsAsset(Of))
	{
		return Fail(Node, FString::Printf(TEXT("%s is %s's, which the match doesn't have. A simulated graph uses the variables of simulated Actors, their simulated components and the project's data assets."), *Is->GetVarNameString(), *GetNameSafe(Of)));
	}
	// A Blueprint's own that the match doesn't keep
	const FProperty* Its = FindFProperty<FProperty>(Of, Is->GetVarName());
	const UBlueprint* By = Its ? Cast<UBlueprint>(Its->GetOwnerClass()->ClassGeneratedBy) : nullptr;
	const int32 At = By ? FBlueprintEditorUtils::FindNewVariableIndex(By, Is->GetVarName()) : INDEX_NONE;
	if (At != INDEX_NONE)
	{
		const FBPVariableDescription& Var = By->NewVariables[At];
		const bool bAsset = Purr::IsAsset(Of);
		if (!bAsset && (Var.PropertyFlags & CPF_Transient))
		{
			return Fail(Node, FString::Printf(TEXT("%s is Transient, so it's this machine's and the match has none of it. For one the match keeps, untick Transient in its Details, under Advanced."), *Is->GetVarNameString()));
		}
		if (TypeName(Var.VarType).IsEmpty() && !IsAction(Var.VarType))
		{
			return Fail(Node, FString::Printf(TEXT("%s is of a type only Unreal has, so the match has none of it. Read it in Event Tick or an event of this machine's%s."), *Is->GetVarNameString(), bAsset ? TEXT(", from the same asset") : TEXT("")));
		}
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
		return Wrapped(Out(Pin->ParentPin)) + TEXT(".") + (TypeName(Pin->ParentPin->PinType) == TEXT("FTransform") ? PlacePart(Part)
			: Member(Node, Cast<UScriptStruct>(Pin->ParentPin->PinType.PinSubCategoryObject.Get()), Part));
	}
	if (const UEdGraphPin* On = Through(Pin)) return In(On);
	if (const UK2Node_TemporaryVariable* Is = Cast<UK2Node_TemporaryVariable>(Node)) return Temporary(Is);
	if (Cast<UK2Node_SetFieldsInStruct>(Node))
	{
		const UEdGraphPin* Of = Node->FindPinChecked(TEXT("StructRef"));
		const FString* Copy = Kept.Find(Of); // Place
		if (!Copy && IsCopy(Of) && !Ran.Contains(Node))
		{
			return Fail(Node, TEXT("It sets members of a copy, which another part of the graph doesn't have. Set a variable to its Struct Out, and read that there."));
		}
		return Copy ? Use(*Copy, Of) : In(Of);
	}
	if (Cast<UK2Node_Self>(Node)) return TEXT("this");
	if (const UK2Node_MatchResult* Ends = Cast<UK2Node_MatchResult>(Node)) return Result(Ends);
	if (const UClass* Of = Cast<UClass>(Pin->PinType.PinSubCategoryObject.Get()); Of && Of->IsChildOf(UTimelineComponent::StaticClass()))
	{
		return Fail(Node, TEXT("The match plays a Timeline by the nodes that name it: wire this straight to the Target of one, like Play or Get Playback Position."));
	}
	if (Cast<UK2Node_VariableSet>(Node) || (Cast<UK2Node_VariableGet>(Node) && !Node->FindPin(S::PN_Then))) return Variable(Node);
	if (const UK2Node_Timeline* Is = Cast<UK2Node_Timeline>(Node)) return TimelineOut(Is, Pin);
	if (!Ran.Contains(Node) && IsRun(Node)) return Before(Pin);
	if (IsLoop(Node)) return Looped(Node, Pin); // Its body is over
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
		if (Name == TEXT("BreakQuat"))
		{
			return Wrapped(In(Node, TEXT("InQuat"))) + TEXT(".") + Pin->PinName.ToString();
		}
		if (Name == TEXT("BreakTransform"))
		{
			return Wrapped(In(Node, TEXT("InTransform"))) + TEXT(".") + PlacePart(Pin->PinName.ToString());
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
			if (Pin->PinName == TEXT("HitBoneName")) return Wrapped(In(Node, TEXT("Hit"))) + TEXT(".BoneName");
			const FString Part = Pin->PinName.ToString(), Hit = Wrapped(In(Node, TEXT("Hit")));
			if (Part == TEXT("HitActor")) return Hit + TEXT(".GetActor()");
			return Says.Contains(Part) ? Hit + TEXT(".") + Part
				: Fail(Node, FString::Printf(TEXT("The match's trace doesn't say '%s'. It says Blocking Hit, Time, Distance, Location, Impact Point, Impact Normal, Hit Actor and Hit Bone Name."), *Pin->GetDisplayName().ToString()));
		}
		const UFunction* Function = Is->GetTargetFunction();
		const UClass* Of = Function ? Function->GetOwnerClass()->GetAuthoritativeClass() : nullptr;
		auto Forget = [this, Node]
		{
			for (const UEdGraphPin* One : Node->Pins)
			{
				Kept.Remove(One);
			}
		};
		const TCHAR* Form = Of == UKismetStringLibrary::StaticClass() || Of == UKismetMathLibrary::StaticClass() ? Purr::LibraryForm(Name) : nullptr;
		const bool bGives = Form && FCString::Strstr(Form, *(TEXT("{") + Pin->PinName.ToString() + TEXT("}")));
		if (const FString Most = MostOf(Is, Pin); !Most.IsEmpty())
		{
			return Most;
		}
		if (bGives || (Of && IsProjects(Function) && Pin != Given(Is) && Pin->PinName != S::PN_ReturnValue))
		{
			// A pure call with more than one output, Split's or a const C++ method's: run once for what reads it, as Blueprint
			// does, each output a local of its own, made again where it's read again
			Put(Node, Call(Is) + TEXT(";"));
			const FString Got = Kept.FindRef(Pin);
			Forget();
			return Got.IsEmpty() ? Fail(Node, FString::Printf(TEXT("A simulated graph can't have its '%s'."), *Pin->GetDisplayName().ToString())) : Use(Got, Pin);
		}
		const FString Said = Call(Is);
		Forget(); // Its other outputs too, which it set here: they're asked for again where they're read
		return Said;
	}
	if (const UK2Node_DynamicCast* Is = Cast<UK2Node_DynamicCast>(Node))
	{
		if (!Is->IsNodePure())
		{
			return Keep(Pin);
		}
		return Casts(Is);
	}
	if (const UK2Node_GetArrayItem* Is = Cast<UK2Node_GetArrayItem>(Node))
	{
		return In(Is->GetTargetArrayPin()) + TEXT("[") + In(Node->Pins[1]) + TEXT("]");
	}
	if (Cast<UK2Node_EnumLiteral>(Node)) return In(Node, UK2Node_EnumLiteral::GetEnumInputPinName());
	if (Cast<UK2Node_GetEnumeratorName>(Node))
	{
		const UEdGraphPin* Its = Node->FindPin(TEXT("Enumerator"), EGPD_Input);
		const UEdGraphPin* From = Its ? Past(Its) : nullptr;
		const UEnum* Enum = From ? Cast<UEnum>(From->PinType.PinSubCategoryObject.Get()) : nullptr;
		return Enum ? Named(*Enum, In(Its), !Cast<UK2Node_GetEnumeratorNameAsString>(Node)) : Fail(Node, TEXT("Wire an enum to it."));
	}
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
		// The options say which enum it gives where the pin doesn't
		const bool bTyped = Cast<UEnum>(Pin->PinType.PinSubCategoryObject.Get()) || !Cast<UEnum>(Options[0]->PinType.PinSubCategoryObject.Get());
		const bool bPicks = !Pin->PinType.IsContainer() && Kind != S::PC_Interface && Kind != S::PC_Class && (Kind != S::PC_Object || Purr::IsAsset(Cast<UClass>(Pin->PinType.PinSubCategoryObject.Get())));
		FString Picked = bPicks ? Nothing((bTyped ? Pin : Options[0])->PinType) : FString();
		if (Picked.IsEmpty())
		{
			return Fail(Node, TEXT("A Select by a number or an enum picks a number, a bool, text, a struct, a data asset or an enum that has an entry of 0 in a simulated graph. Use a Branch for others."));
		}
		for (int32 k = Options.Num() - 1; k >= 0; k--)
		{
			const FString Case = Enum ? Entry(Type, Options[k]->PinName.ToString()) : FString::FromInt(k);
			Picked = FString::Printf(TEXT("(%s == %s ? %s : %s)"), *At, *Case, *In(Options[k]), *Picked);
		}
		return Picked;
	}
	const UK2Node_MakeStruct* Makes = Cast<UK2Node_MakeStruct>(Node);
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
	if (Makes && Makes->StructType && !Type.IsEmpty() && !Purr::IsMath(Makes->StructType)) // FIntPoint{1, 2} has no names in C++
	{
		return Make(Node, *Makes->StructType, Node->Pins);
	}
	if ((Makes || Cast<UK2Node_MakeArray>(Node) || Cast<UK2Node_MakeSet>(Node)) && !Type.IsEmpty())
	{
		FString Items;
		for (const UEdGraphPin* One : Node->Pins)
		{
			if (One->Direction == EGPD_Input && !IsExec(One) && !One->ParentPin)
			{
				Items += (Items.IsEmpty() ? FString() : FString(TEXT(", "))) + In(One);
			}
		}
		return Type + (Makes ? TEXT("(") + Items + TEXT(")") : TEXT("{") + Items + TEXT("}"));
	}
	if (const UK2Node_BreakStruct* Is = Cast<UK2Node_BreakStruct>(Node))
	{
		for (const UEdGraphPin* One : Node->Pins)
		{
			if (One->Direction == EGPD_Input && !IsExec(One))
			{
				return Wrapped(In(One)) + TEXT(".") + Member(Node, Is->StructType, Pin->PinName.ToString());
			}
		}
	}
	return CantUse(Node);
}

FString FPurrGraphWriter::CantUse(const UEdGraphNode* Node)
{
	const FString Name = Node->GetClass()->GetName();
	return Fail(Node, Name.Contains(TEXT("SpawnActor")) ? TEXT("Spawn with Match Spawn, so every machine has it.")
		: Name.Contains(TEXT("Delegate")) ? TEXT("An Event Dispatcher tells the objects of this machine. In the match, send an event with Match Send To, which On <Event> (Simulated) and (Local) hear.")
		: Name.Contains(TEXT("DoOnceMultiInput")) ? TEXT("Use Do Once and a Branch, or a variable that says it was done.")
		: TEXT("A simulated graph can't use this node. It has variables, math, flow, the nodes of Cheetah > Match and Cheetah > Input, and functions of simulated Actors. What this machine alone shows or plays goes in Event Tick."));
}

// What one of a type starts with: an enum's entry of 0
FString FPurrGraphWriter::Nothing(const FEdGraphPinType& Type)
{
	const FName Kind = Type.PinCategory;
	const UObject* Of = Type.PinSubCategoryObject.Get();
	const FString Name = TypeName(Type);
	if (Type.IsContainer() && !Name.IsEmpty()) return Name + TEXT("()");
	if (const UEnum* Enum = Kind == S::PC_Byte || Kind == S::PC_Enum ? Cast<UEnum>(Of) : nullptr) return Enum->IsValidEnumValue(0) && !Name.IsEmpty() ? Entry(Name, Enum->GetNameStringByValue(0)) : FString();
	return Kind == S::PC_Boolean ? TEXT("false")
		: Kind == S::PC_Int || Kind == S::PC_Int64 || Kind == S::PC_Byte || Kind == S::PC_Real ? TEXT("0")
		: Kind == S::PC_String ? TEXT("FString()")
		: Kind == S::PC_Name ? TEXT("NAME_None")
		: (Kind == S::PC_Object || Kind == S::PC_Interface || Kind == S::PC_Class) && !Name.IsEmpty() ? TEXT("nullptr")
		: Of == TBaseStructure<FVector>::Get() ? TEXT("FVector::ZeroVector")
		: Of == TBaseStructure<FRotator>::Get() ? TEXT("FRotator::ZeroRotator")
		: Kind == S::PC_Struct && !Name.IsEmpty() ? Name + TEXT("()")
		: FString();
}

bool FPurrGraphWriter::CanCast(const UClass* Class)
{
	return Purr::IsSimulated(Class) || Purr::IsAsset(Class) || IsFace(Class) || Class == ANavLinkProxy::StaticClass();
}

// `Cast<AHero>(Other)`: an interface's own is what it's of
FString FPurrGraphWriter::Casts(const UK2Node_DynamicCast* Node)
{
	const UClass* To = Node->TargetType;
	if (!CanCast(To))
	{
		return Fail(Node, NoCast);
	}
	const UEdGraphPin* Pin = Node->GetCastSourcePin(), *From = Past(Pin);
	const FString Is = In(Pin);
	const bool bFace = From && From->PinType.PinCategory == S::PC_Interface && Pin->PinType.PinCategory != S::PC_Object;
	return TEXT("Cast<") + (IsFace(To) ? NameOfFace(To) : NameOf(To)) + TEXT(">(") + (bFace ? Wrapped(Is) + TEXT(".GetObject()") : Is) + TEXT(")");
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

// What a node that moves an Actor says of the way there, for the end of its call
FString FPurrGraphWriter::Moves(const UK2Node_CallFunction* Node)
{
	auto Ticked = [&](const TCHAR* Name)
	{
		const UEdGraphPin* Pin = Node->FindPin(Name, EGPD_Input);
		if (Pin && Past(Pin))
		{
			Fail(Node, FString::Printf(TEXT("Tick or untick '%s' on the node, with no wire to it: the match's build reads it."), *Pin->GetDisplayName().ToString()));
		}
		return Pin && Pin->DefaultValue.ToBool();
	};
	if (const UEdGraphPin* Socket = Node->FindPin(TEXT("SocketName"), EGPD_Input); Socket && (Past(Socket) || !(Socket->DefaultValue.IsEmpty() || Socket->DefaultValue == TEXT("None"))))
	{
		return Fail(Node, TEXT("A socket goes by the animation this machine shows, and the match has none. Leave Socket Name empty and say where it is with Set Actor Relative Location. To show a mesh in a hand, attach the mesh there in Event Tick."));
	}
	if (Ticked(TEXT("bSweep")))
	{
		return Fail(Node, TEXT("The match doesn't sweep an Actor to where it's put, so it goes through what's in the way. Untick Sweep, and ask first with Match Line Trace By Channel. A Purr Character Movement walks without going through."));
	}
	return Ticked(TEXT("bTeleport")) ? TEXT(", false, nullptr, ETeleportType::TeleportPhysics") : Ticked(TEXT("bTeleportPhysics")) ? TEXT(", ETeleportType::TeleportPhysics") : TEXT("");
}

// A simulated class's own, a Blueprint Function Library's, a data asset's, a static one of any C++ class under Source, or what
// a curve is asked: purr reads them all
bool FPurrGraphWriter::IsProjects(const UFunction* Function)
{
	const UClass* Of = Function ? Function->GetOwnerClass()->GetAuthoritativeClass() : nullptr;
	if (Purr::IsSimulated(Of))
	{
		return Of != ASimulatedActor::StaticClass() && Of != USimulatedComponent::StaticClass();
	}
	if (IsFace(Of))
	{
		return true;
	}
	if (Of && Of->IsChildOf(UCurveBase::StaticClass()))
	{
		static const TSet<FName> Asked = { "GetFloatValue", "GetVectorValue", "GetLinearColorValue", "GetClampedLinearColorValue", "GetUnadjustedLinearColorValue", "GetTimeRange" };
		return Asked.Contains(Function->GetFName());
	}
	if (FPurrBlueprints::IsLibrary(Of) || (Purr::IsAsset(Of) && Of->ClassGeneratedBy))
	{
		return true;
	}
	FString Header;
	return Of && Function->HasAnyFunctionFlags(FUNC_Native) && (Function->HasAnyFunctionFlags(FUNC_Static) || Purr::IsAsset(Of)) && Of->HasAnyClassFlags(CLASS_Native) && !Of->HasMetaData(TEXT("Purr")) // purr's own header of a .purr file
		&& FSourceCodeNavigation::FindClassHeaderPath(Of, Header) && FPaths::IsUnderDirectory(Header, FPurrBuild::SourceFolder());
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
		const UClass* Base = Function->GetOwnerClass()->GetAuthoritativeClass();
		const FName Name = Function->GetFName();
		if (!FPurrBlueprints::MayCallParent(Base, Name))
		{
			return Fail(Node, TEXT("In the match, what the parent does runs by itself, just before this. Delete this node."));
		}
		// A native event's own body has C++'s name for it, which purr reads as the base's method (compiler/unreal/lex.c)
		const bool bNamed = FPurrBlueprints::Overridden(Base, Name) || (Base->HasAnyClassFlags(CLASS_Native) && Function->HasAnyFunctionFlags(FUNC_BlueprintEvent));
		Owner.Need(Base, Name, Node);
		return TEXT("Super::") + Purr::CodeName(Function->GetName()) + (bNamed ? TEXT("_Implementation(") : TEXT("(")) + FString::Join(Handed(Node, Function), TEXT(", ")) + TEXT(")");
	}
	if (const UClass* Face = FaceOf(Function))
	{
		return FaceCall(Node, Face);
	}
	const UClass* Of = Function->GetOwnerClass()->GetAuthoritativeClass();
	const FName Name = Function->GetFName();
	if (Of == UPurrMatchNodes::StaticClass() && (Name == TEXT("RestartStateMachine") || Name == TEXT("TicksInState")))
	{
		return MachineCall(Node);
	}
	if (IsTimer(Function))
	{
		return TimerCall(Node);
	}
	if (Of == UTimelineComponent::StaticClass())
	{
		return TimelineCall(Node);
	}
	if (Of == UDataTableFunctionLibrary::StaticClass())
	{
		return TableCall(Node);
	}
	if (Of == ULevelStreaming::StaticClass() && Name == TEXT("IsLevelLoaded"))
	{
		const UEdGraphPin* From = Past(Node->FindPin(S::PN_Self, EGPD_Input));
		const UK2Node_CallFunction* Asked = From ? Cast<UK2Node_CallFunction>(From->GetOwningNode()) : nullptr;
		const FString Level = Asked && Asked->FunctionReference.GetMemberName() == TEXT("GetStreamingLevel") ? LevelOn(Asked->FindPin(TEXT("PackageName")), false) : FString();
		if (Level.IsEmpty())
		{
			return Fail(Node, TEXT("Wire Get Streaming Level to its Target, with the level's name typed in Package Name: the match's build reads which levels it streams."));
		}
		return FString::Printf(TEXT("UGameplayStatics::GetStreamingLevel(%s, TEXT(\"%s\"))->IsLevelLoaded()"), Me, *Level);
	}
	const bool bLibrary = Of == UKismetMathLibrary::StaticClass() || Of == UKismetStringLibrary::StaticClass() || Of == UKismetSystemLibrary::StaticClass()
		|| Of == UKismetArrayLibrary::StaticClass() || IsMapOrSet(Of) || Of == UPurrMatchNodes::StaticClass() || Of == UPurrInputNodes::StaticClass();
	const FString Arc = Of == UGameplayStatics::StaticClass() && Name == TEXT("SuggestProjectileVelocity_CustomArc")
		? FString::Printf(TEXT("UGameplayStatics::SuggestProjectileVelocity_CustomArc(%s, {OutLaunchVelocity}, {1}, {2}, {3}, {4})"), Me) : FString();
	const bool bBody = Of == UPurrBodyComponent::StaticClass() || Of == UPurrWheelComponent::StaticClass() || Of == UPurrAnimatorComponent::StaticClass();
	const bool bOwn = IsProjects(Function);
	const bool bActor = Of == ASimulatedActor::StaticClass() || (!bOwn && Of->IsChildOf(AActor::StaticClass()) && !Of->IsChildOf(ASimulatedActor::StaticClass()));
	const bool bPart = Of == UActorComponent::StaticClass() && Name == TEXT("GetOwner");
	if (Of == ANavLinkProxy::StaticClass())
	{
		if (Name == TEXT("SetSmartLinkEnabled")) return On(Node) + TEXT("SetSmartLinkEnabled(") + In(Node, TEXT("bEnabled")) + TEXT(")");
		if (Name == TEXT("IsSmartLinkEnabled") || Name == TEXT("HasMovingAgents")) return On(Node) + Name.ToString() + TEXT("()");
		return Fail(Node, Name == TEXT("ResumePathFollowing") ? FString(GoesOn)
			: FString::Printf(TEXT("The match has a Nav Link Proxy's Set Smart Link Enabled, Is Smart Link Enabled and Has Moving Agents. It has no %s."), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString()));
	}
	const bool bShared = !bLibrary && Of->IsNative() && Of->HasMetaData(TEXT("Purr")); // A header purr wrote of the project's .purr files has it
	if (bActor && Name == TEXT("GetComponentByClass"))
	{
		const UEdGraphPin* Pin = Node->FindPin(TEXT("ComponentClass"));
		const UClass* Class = Pin && Pin->LinkedTo.IsEmpty() ? Cast<UClass>(Pin->DefaultObject) : nullptr;
		const UClass* const Ours[] = { UPurrBodyComponent::StaticClass(), UPurrAnimatorComponent::StaticClass(), UPurrWheelComponent::StaticClass(), UPhysicsConstraintComponent::StaticClass(), UNavModifierComponent::StaticClass(), UNavLinkCustomComponent::StaticClass() };
		const UClass* const* Is = !Class ? nullptr : Algo::FindByPredicate(Ours, [Class, &Ours](const UClass* One) { return Class == One || ((One == Ours[0] || One == Ours[1]) && Class->IsChildOf(One)); });
		if (Class && !Is && Class->IsChildOf(USceneComponent::StaticClass()))
		{
			return Fail(Node, FString::Printf(TEXT("The match knows a component with a place by its name, not its class. Drag the %s itself from the Components panel into the graph, and wire that."), *Class->GetDisplayNameText().ToString()));
		}
		if (!Is && !Purr::IsSimulated(Class))
		{
			return Fail(Node, TEXT("Choose a simulated component's class in 'Component Class', or Purr Body, Purr Animator, Purr Wheel, Physics Constraint or Nav Modifier: the match has no other components."));
		}
		return On(Node) + TEXT("FindComponentByClass<") + (Is ? Purr::CodeName(**Is) : NameOf(Class)) + TEXT(">()");
	}
	if (bActor && Name == TEXT("K2_GetComponentsByClass"))
	{
		const UEdGraphPin* Pin = Node->FindPin(TEXT("ComponentClass"));
		const UEdGraphPin* Gives = Node->GetReturnValuePin();
		if (!Pin || !Gives || Pin->LinkedTo.Num() || (Pin->DefaultObject != UPurrWheelComponent::StaticClass() && Pin->DefaultObject != UPhysicsConstraintComponent::StaticClass()))
		{
			return Fail(Node, TEXT("Choose Purr Wheel or Physics Constraint in 'Component Class': an Actor of the match has several of those, and one of any other. Get Component by Class gives that one."));
		}
		const FString Found = Keep(Gives);
		Put(Node, On(Node) + TEXT("GetComponents(") + Found + TEXT(");"));
		if (Node->IsNodePure())
		{
			Kept.Remove(Gives); // Asked again where it's read again
		}
		return Found;
	}
	if (bActor && Name == TEXT("GetAttachedActors"))
	{
		const UEdGraphPin* Gives = Node->FindPin(TEXT("OutActors"), EGPD_Output);
		if (!Gives)
		{
			return CantUse(Node);
		}
		const FString Found = Keep(Gives);
		Put(Node, On(Node) + TEXT("GetAttachedActors(") + Found + TEXT(", ") + In(Node, TEXT("bResetArray")) + TEXT(", ") + In(Node, TEXT("bRecursivelyIncludeAttachedActors")) + TEXT(");"));
		if (Node->IsNodePure())
		{
			Kept.Remove(Gives);
		}
		return Found;
	}
	const UEdGraphPin* Target = Past(Node->FindPin(S::PN_Self, EGPD_Input));
	const UClass* Aims = Target ? Cast<UClass>(Target->PinType.PinSubCategoryObject.Get()) : nullptr;
	if (!bPart && (Of == UPhysicsConstraintComponent::StaticClass() || (Aims && Aims->IsChildOf(UPhysicsConstraintComponent::StaticClass()))))
	{
		return ConstraintCall(Node);
	}
	if (Aims && Aims->IsChildOf(UPurrWheelComponent::StaticClass()) && !bBody && !bPart)
	{
		if (Name == TEXT("K2_GetComponentLocation")) return On(Node) + TEXT("GetComponentLocation()");
		if (Name == TEXT("K2_GetComponentRotation")) return On(Node) + TEXT("GetComponentRotation()");
		return Fail(Node, TEXT("The match moves a wheel by itself, on its suspension. Read where it is with Get World Location and Get World Rotation, move where it rests with Set Rest Location, and turn it on and off with Set Wheel Enabled."));
	}
	if (Of == UBoxComponent::StaticClass() || Of == USphereComponent::StaticClass() || Of == UCapsuleComponent::StaticClass()) // How big one is (compiler/unreal/colliders.inc)
	{
		static const TSet<FName> Its = { "SetBoxExtent", "GetUnscaledBoxExtent", "GetScaledBoxExtent", "SetSphereRadius", "GetUnscaledSphereRadius", "GetScaledSphereRadius", "SetCapsuleSize", "SetCapsuleRadius",
			"SetCapsuleHalfHeight", "GetUnscaledCapsuleRadius", "GetUnscaledCapsuleHalfHeight", "GetUnscaledCapsuleHalfHeight_WithoutHemisphere", "GetScaledCapsuleRadius", "GetScaledCapsuleHalfHeight",
			"GetScaledCapsuleHalfHeight_WithoutHemisphere", "GetUnscaledCapsuleSize", "GetUnscaledCapsuleSize_WithoutHemisphere", "GetScaledCapsuleSize", "GetScaledCapsuleSize_WithoutHemisphere" };
		if (!Its.Contains(Name))
		{
			return Fail(Node, FString::Printf(TEXT("The match has the size of a Box, a Sphere and a Capsule Collision, by nodes like Set Box Extent and Get Unscaled Capsule Half Height, and no %s."), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString()));
		}
		const FString Which = On(Node);
		FString Takes;
		for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
		{
			const UEdGraphPin* Pin = Node->FindPin(It->GetFName());
			if (It->HasAnyPropertyFlags(CPF_ReturnParm) || !Pin || It->GetFName() == TEXT("bUpdateOverlaps")) continue;
			Takes += (Takes.IsEmpty() ? TEXT("") : TEXT(", ")) + (Pin->Direction == EGPD_Output ? Keep(Pin) : In(Pin));
		}
		return Which + Name.ToString() + TEXT("(") + Takes + TEXT(")");
	}
	if (Aims && Aims->IsChildOf(UNavModifierComponent::StaticClass()) && !bPart) // What it cuts the NavMesh by (compiler/unreal/obstacles.inc)
	{
		if (Name == TEXT("SetAreaClass")) return On(Node) + TEXT("SetAreaClass(") + In(Node, TEXT("NewAreaClass")) + TEXT(")");
		if (Name == TEXT("SetNavigationRelevancy")) return On(Node) + TEXT("SetNavigationRelevancy(") + In(Node, TEXT("bRelevant")) + TEXT(")");
		return Fail(Node, Name == TEXT("SetAreaClassToReplace") ? FString(OverAll)
			: FString::Printf(TEXT("The match has a Nav Modifier's Area Class, by Set Area Class and Get Area Class, and Set Navigation Relevancy, which turns it off and on. It has no %s."), *Node->GetNodeTitle(ENodeTitleType::ListView).ToString()));
	}
	if (Of == USceneComponent::StaticClass() && Aims && Aims->IsChildOf(USceneComponent::StaticClass())) // ...and where it is (compiler/unreal/scenes.inc)
	{
		static const TSet<FName> Places = { "K2_GetComponentLocation", "K2_GetComponentRotation", "K2_GetComponentToWorld", "K2_GetComponentScale", "GetForwardVector", "GetRightVector", "GetUpVector", "GetRelativeTransform",
			"K2_SetRelativeLocation", "K2_SetRelativeRotation", "K2_SetRelativeLocationAndRotation", "K2_SetRelativeTransform", "SetRelativeScale3D", "K2_AddRelativeLocation", "K2_AddRelativeRotation", "K2_AddLocalOffset",
			"K2_AddLocalRotation", "K2_AddWorldOffset", "K2_AddWorldRotation", "K2_SetWorldLocation", "K2_SetWorldRotation", "K2_SetWorldLocationAndRotation", "K2_SetWorldTransform", "SetWorldScale3D" };
		if (Places.Contains(Name))
		{
			TArray<FString> Takes;
			bool bJumps = false;
			const UEdGraphPin* Sweeps = nullptr;
			for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
			{
				const UEdGraphPin* Pin = Node->FindPin(It->GetFName());
				if (!Pin || It->HasAnyPropertyFlags(CPF_ReturnParm)) continue;
				if (Pin->PinName == TEXT("bSweep")) Sweeps = Pin;
				else if (Pin->PinName == TEXT("bTeleport")) bJumps = Past(Pin) || Pin->DefaultValue.ToBool();
				else if (Pin->PinName != TEXT("SweepHitResult")) Takes.Add(In(Pin));
			}
			const UEdGraphPin* Jump = bJumps ? Node->FindPin(TEXT("bTeleport")) : nullptr;
			if (Jump && Past(Jump))
			{
				return Fail(Node, TEXT("Tick 'Teleport' on the node or leave it empty, with no wire to it: the match's build reads it. For one of two, branch to a node for each."));
			}
			if (Sweeps && (Past(Sweeps) || Sweeps->DefaultValue.ToBool()))
			{
				return Fail(Node, TEXT("The match moves a component with no sweep. Untick 'Sweep', and where something may be in its way, trace there first with Line Trace By Channel or Sphere Trace By Channel."));
			}
			if (Jump)
			{
				Takes.Append({ TEXT("false"), TEXT("nullptr"), TEXT("ETeleportType::TeleportPhysics") });
			}
			const FString Is = Name == TEXT("K2_GetComponentToWorld") ? TEXT("GetComponentTransform") : Name.ToString().Replace(TEXT("K2_"), TEXT(""));
			return On(Node) + Is + TEXT("(") + FString::Join(Takes, TEXT(", ")) + TEXT(")");
		}
		return Fail(Node, FString::Printf(TEXT("The match has where a component is, by Get World Location, Get World Rotation, Get Forward Vector, Set Relative Location, Set Relative Rotation, Set World Location and the rest that say its place, and no %s. What a component shows is this machine's: change it in Event Tick or a Local event."),
			*Node->GetNodeTitle(ENodeTitleType::ListView).ToString()));
	}
	if (Of == UPrimitiveComponent::StaticClass()) // One collision component turned off and on (compiler/unreal/colliders.inc)
	{
		static const TMap<FName, const TCHAR*> Asks = { { "GetCollisionEnabled", TEXT("GetCollisionEnabled()") }, { "K2_IsCollisionEnabled", TEXT("IsCollisionEnabled()") },
			{ "K2_IsQueryCollisionEnabled", TEXT("IsQueryCollisionEnabled()") }, { "K2_IsPhysicsCollisionEnabled", TEXT("IsPhysicsCollisionEnabled()") } };
		if (Name == TEXT("SetCollisionEnabled")) return On(Node) + TEXT("SetCollisionEnabled(") + In(Node, TEXT("NewType")) + TEXT(")");
		if (const TCHAR* const* Ask = Asks.Find(Name)) return On(Node) + *Ask;
		return Fail(Node, FString::Printf(TEXT("The match has a component's Set Collision Enabled and Get Collision Enabled, where it is, like Get World Location and Set Relative Location, and the size of a Box, a Sphere and a Capsule Collision, like Set Box Extent, and no %s. What the Actor meets and how it moves is its Purr Body's: use that node of the Body's. What a component shows is this machine's: change it in Event Tick or a Local event."),
			*Node->GetNodeTitle(ENodeTitleType::ListView).ToString()));
	}
	const TCHAR* Sign = bLibrary ? Purr::OperatorOf(Name.ToString()) : nullptr;
	const TCHAR* Form = !Arc.IsEmpty() ? *Arc : bLibrary ? Purr::LibraryForm(Name) : bActor ? Purr::ActorForm(Name) : bPart ? TEXT("GetOwner()")
		: Of == UPurrAnimatorComponent::StaticClass() && Name == TEXT("IsStateName") ? TEXT("({0}).IsName({1})") : nullptr;
	// These give 0 by 0, and by a vector with a 0 in it, which the match's `/` does for whole numbers alone
	static const TSet<FName> Divides = { "Divide_DoubleDouble", "Divide_VectorVector", "Divide_VectorFloat", "Divide_VectorInt", "Divide_Vector2DVector2D", "Divide_Vector2DFloat", "Divide_IntPointIntPoint" };
	const UEdGraphPin* By = Sign && Divides.Contains(Name) ? Node->FindPin(TEXT("B")) : nullptr;
	const bool bNumber = By && (By->PinType.PinCategory == S::PC_Real || By->PinType.PinCategory == S::PC_Int);
	if (By && (By->LinkedTo.Num() || !bNumber || FCString::Atod(*By->DefaultValue) == 0)) // A number written on the pin is seen not to be 0
	{
		return FString::Printf(TEXT("UKismetMathLibrary::%s(%s, %s)"), *Name.ToString(), *In(Node, TEXT("A")), *In(By));
	}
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
		// What two Bytes add up to is a Byte in a graph, and an int32 in C++
		return CastField<FByteProperty>(Function->GetReturnProperty()) ? TEXT("static_cast<uint8>(") + Whole + TEXT(")") : Whole;
	}
	if (!Form && IsMapOrSet(Of))
	{
		return Fail(Node, TEXT("The match's maps and sets have no places by number. Go through one with For Each Loop, or take an array of it with Keys, Values or To Array."));
	}
	if (!Form && !bOwn && !bBody && !bShared)
	{
		const FString Said = Name.ToString();
		const bool bSystem = Of == UKismetSystemLibrary::StaticClass(); // (a Widget has a Set Visibility too, which isn't the match's)
		const bool bAsks = bSystem || Of == APlayerController::StaticClass() || Of == AController::StaticClass() || Of == APawn::StaticClass() || Of == UNavigationSystemV1::StaticClass();
		if (const FString Own = bAsks ? OwnNode(Function) : FString(); !Own.IsEmpty())
		{
			return Fail(Node, FString::Printf(TEXT("It asks this machine alone. Use %s, which asks the match."), *Own));
		}
		if (const TCHAR* Own = bSystem || Of == UGameplayStatics::StaticClass() ? OwnTime(Said) : nullptr)
		{
			return Fail(Node, FString::Printf(TEXT("It's this machine's time. Use %s, which is the same on every machine."), Own));
		}
		return Fail(Node, Of == UPurrInputNodes::StaticClass() ? TEXT("This machine sets its player's input: put Set Input in Event Tick, or after an input event. A simulated graph reads it from the Simulated Tick node that has the struct's name.")
			: Of == UPurrPacketNodes::StaticClass() ? TEXT("Every machine runs this graph, so each would send one. Use Match Send for what everyone should see or hear, which never gets lost. A packet is this machine's own: put Send Packet in Event Tick, or after an input event.")
			: Said.Contains(TEXT("SpawnActor")) ? TEXT("Spawn with Match Spawn, so every machine has it.")
			: Said == TEXT("PrintText") ? TEXT("The match has no Text. Use Print String.")
			: Said == TEXT("LaunchCharacter") ? TEXT("The match moves a character by its Purr Character Movement. Use that component's Launch, which takes the same.")
			: Said.Contains(TEXT("SuggestProjectileVelocity")) ? TEXT("Use Suggest Projectile Velocity Custom Arc, which the match works out by its own gravity.")
			: bSystem && (Said.Contains(TEXT("TraceSingle")) || Said.Contains(TEXT("TraceMulti")) || Said.Contains(TEXT("Overlap")))
				? TEXT("It asks this machine alone. The match has Match Line Trace By Channel and its like, and Match Sphere, Box and Capsule Overlap Actors.")
			: Said.Contains(TEXT("TimeDilation")) || Said == TEXT("SetGamePaused") ? TEXT("That's this machine's alone. Use Match Set Time Scale, which slows the match down on every machine: 0 pauses it and 1 is its normal speed.")
			: Said == TEXT("HasAuthority") || Said == TEXT("IsServer") || Said == TEXT("IsDedicatedServer") || Said == TEXT("IsStandalone")
				? TEXT("Every machine runs this graph, and the server's is what counts. Draw what happens, with no branch for the server.")
			: Said == TEXT("MatchMeshGetTriangles") ? TEXT("It's the order Unreal draws them in, for Event Tick and this machine's own events. In the match they're the mesh's Indices.")
			: Said.StartsWith(TEXT("Random")) ? TEXT("Each machine would roll its own. Use Match Random Integer or Match Random Float.")
			: Said == TEXT("LinearColor_SetRandomHue") ? TEXT("Each machine would roll its own. Use HSV to RGB, with Match Random Float from 0 to 360 for its Hue.")
			: Purr::RollsArray(Name) ? Purr::RollsArray(Name)
			: Of->IsChildOf(UCurveBase::StaticClass()) ? TEXT("In the match a curve gives its value at a time: Get Float Value or Get Vector Value, and Get Time Range.")
			: bLibrary ? TEXT("The match has no such function yet. Work it out with the simpler math nodes.")
			: TEXT("A simulated graph can't call it: only this machine would. Set a variable here, and do this in Event Tick by what the variable says."));
	}

	if (Of == UPurrMatchNodes::StaticClass() && (Name == TEXT("MatchSend") || Name == TEXT("MatchSendTo")))
	{
		const UEdGraphPin* Its = Node->FindPin(TEXT("Event"), EGPD_Input);
		Its = Its && Past(Its) ? Past(Its) : Its;
		Says(Node, Its ? Cast<UScriptStruct>(Its->PinType.PinSubCategoryObject.Get()) : nullptr, false);
	}
	const FString How = bActor ? Moves(Node) : FString();
	TArray<FString> Takes;
	TMap<FString, FString> Sets;
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		const UEdGraphPin* Pin = Node->FindPin(It->GetFName());
		if (It->GetFName() == WorldContext)
		{
			continue; // A Blueprint library's, which Unreal hands each and no graph sees
		}
		if ((bOwn || bShared) && !Form && Pin && Pin->Direction == EGPD_Output && !It->HasAnyPropertyFlags(CPF_ReturnParm) && Pin != Given(Node))
		{
			// An output of the project's own function, by reference: the call sets a local that holds it
			Takes.Add(Keep(Pin)); // A pure one's is run as a line of its own just before what reads it: Out
			continue;
		}
		if (It->HasAnyPropertyFlags(CPF_ReturnParm) || (Pin && Pin->Direction == EGPD_Output))
		{
			const bool bHeld = Pin && Form && FCString::Strstr(Form, *(TEXT("{") + It->GetName() + TEXT("}"))); // Its form sets it, by its name
			if (bHeld)
			{
				Sets.Add(TEXT("{") + It->GetName() + TEXT("}"), Keep(Pin));
			}
			else if (Pin && Pin->LinkedTo.Num() && Pin != Given(Node) && Name != TEXT("Map_Find")) // (Out reads its Value by itself)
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
		if (const UObject* Its = Form && Pin && bNamed ? Pin->PinType.PinSubCategoryObject.Get() : nullptr;
			Its && (Its->GetFName() == TEXT("ESearchCase") || Its->GetFName() == TEXT("ESearchDir")) && Past(Pin))
		{
			return Fail(Node, FString::Printf(TEXT("Choose '%s' on the node, with no wire to it: the match's build reads it."), *Pin->GetDisplayName().ToString()));
		}
		const bool bThis = Pin && !Past(Pin) && Function->GetMetaData(FBlueprintMetadata::MD_DefaultToSelf) == It->GetName();
		Takes.Add(bThis ? FString(Me) : !Pin || !bNamed ? FString() : bOwn && ByReference(Function, It->GetFName()) ? Place(Pin) : In(Pin));
	}
	if (Form)
	{
		FString Whole; // Not FString::Format, which would read the braces of what it's given
		for (const TCHAR* At = Form; *At; At++)
		{
			const int32 Index = At[0] == '{' && FChar::IsDigit(At[1]) && At[2] == '}' ? At[1] - '0' : INDEX_NONE;
			if (Index == INDEX_NONE)
			{
				const TPair<FString, FString>* Set = At[0] != '{' ? nullptr : Algo::FindByPredicate(Sets, [At](const TPair<FString, FString>& One)
				{
					return FCString::Strncmp(At, *One.Key, One.Key.Len()) == 0;
				});
				if (Set)
				{
					Whole += Set->Value;
					At += Set->Key.Len() - 1;
					continue;
				}
				Whole += *At;
				continue;
			}
			Whole += Takes.IsValidIndex(Index) ? Takes[Index] : FString();
			At += 2;
		}
		Whole.InsertAt(Whole.Len() - !How.IsEmpty(), How);
		return bActor || bPart ? On(Node) + Whole : Whole;
	}
	if ((bShared || bOwn) && Function->HasAnyFunctionFlags(FUNC_Static))
	{
		if (Of->ClassGeneratedBy) // A Blueprint library's
		{
			Owner.Need(Of, Name, Node);
		}
		else if (Purr::IsSimulated(Of))
		{
			NameOf(Of);
		}
		return Purr::CodeName(*Of) + TEXT("::") + Purr::CodeName(Name.ToString()) + TEXT("(") + FString::Join(Takes, TEXT(", ")) + TEXT(")");
	}
	if (!bBody)
	{
		NameOf(Of);
	}
	if (!bBody && !bShared) // (A .purr file's command, which its component has as a method, is all in its header)
	{
		Owner.Need(Of, Name, Node);
	}
	return On(Node) + Purr::CodeName(Name.ToString()) + TEXT("(") + FString::Join(Takes, TEXT(", ")) + TEXT(")");
}
