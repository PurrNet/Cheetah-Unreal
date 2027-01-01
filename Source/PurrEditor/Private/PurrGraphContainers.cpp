// Array, Map and Set nodes of a simulated graph, as what simulated C++ has for TArray, TMap and TSet

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ForEachElementInEnum.h"
#include "K2Node_MapForEach.h"
#include "K2Node_SetForEach.h"
#include "Kismet/BlueprintMapLibrary.h"
#include "Kismet/BlueprintSetLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "PurrGraphForms.h"
#include "PurrNames.h"
#include "Simulated.h"

using S = UEdGraphSchema_K2;

bool FPurrGraphWriter::IsMapOrSet(const UClass* Library)
{
	return Library == UBlueprintMapLibrary::StaticClass() || Library == UBlueprintSetLibrary::StaticClass();
}

bool FPurrGraphWriter::CanKey(const FEdGraphPinType& Type)
{
	const FName Kind = Type.PinCategory;
	const UScriptStruct* Struct = Cast<UScriptStruct>(Type.PinSubCategoryObject.Get());
	const FString Name = Kind == S::PC_Struct && Struct ? Struct->GetStructCPPName() : FString();
	return Kind == S::PC_Int || Kind == S::PC_Int64 || Kind == S::PC_Byte || Kind == S::PC_Enum || Kind == S::PC_String || Kind == S::PC_Name || Kind == S::PC_Object
		|| Name == TEXT("FPlayerID") || Name == TEXT("FIntPoint") || Name == TEXT("FIntVector");
}

// What a loop goes through. A Make node's has no type of its own there, so a local says it
FString FPurrGraphWriter::Looped(const UEdGraphPin* Pin)
{
	const FString Of = In(Pin);
	if (!Of.EndsWith(TEXT("}")))
	{
		return Of;
	}
	const FString All = FString::Printf(TEXT("All%d"), ++Made);
	Put(Pin->GetOwningNode(), FString::Printf(TEXT("const %s %s = %s;"), *TypeName(Pin->PinType), *All, *Of));
	return All;
}

// For Each Loop (Map) and For Each Loop (Set)
const UEdGraphPin* FPurrGraphWriter::RunEach(const UEdGraphNode* Node)
{
	const UK2Node_MapForEach* Map = Cast<UK2Node_MapForEach>(Node);
	const UK2Node_SetForEach* Set = Cast<UK2Node_SetForEach>(Node);
	const UEdGraphPin* Over = Map ? Map->GetMapPin() : Set->GetSetPin();
	const UEdGraphPin* Break = Map ? Map->GetBreakPin() : Set->GetBreakPin();
	if (TypeName(Over->PinType).IsEmpty())
	{
		Fail(Node, TEXT("Wire it to a map or a set the match holds."));
		return nullptr;
	}
	const FString One = FString::Printf(TEXT("Item%d"), ++Made), Key = FString::Printf(TEXT("Key%d"), Made), Is = Looped(Over);
	KeepRound(Map ? Map->GetValuePin() : Set->GetValuePin(), One, false); // After the last there's none, in Unreal either
	if (Map)
	{
		KeepRound(Map->GetKeyPin(), Key, false);
	}
	Put(Node, TEXT("for (const auto& ") + (Map ? TEXT("[") + Key + TEXT(", ") + One + TEXT("]") : One) + TEXT(" : ") + Is + TEXT(")"));
	if (Break && Break->LinkedTo.Num())
	{
		Breaks.Add(Node, TEXT("Stop") + One.Mid(4));
	}
	RunBody(Node, Map ? Map->GetForEachPin() : Set->GetForEachPin(), FString());
	return Follow(Map ? Map->GetCompletedPin() : Set->GetCompletedPin());
}

// ForEach of an enum's entries, in their order, but the one after the last that Unreal adds
const UEdGraphPin* FPurrGraphWriter::RunEntries(const UK2Node_ForEachElementInEnum* Node)
{
	const UEdGraphPin* Is = Node->FindPin(UK2Node_ForEachElementInEnum::EnumOuputPinName);
	const UEdGraphPin* Skips = Node->FindPin(UK2Node_ForEachElementInEnum::SkipHiddenPinName);
	const FString Type = Is ? TypeName(Is->PinType) : FString();
	if (Type.IsEmpty())
	{
		Fail(Node, TEXT("Its enumeration isn't there any more, or isn't one the match can hold. Delete this node, and place the ForEach of another."));
		return nullptr;
	}
	const FString One = FString::Printf(TEXT("Item%d"), ++Made), Count = FString::Printf(TEXT("Index%d"), Made);
	const bool bAsks = Skips && Past(Skips), bSkips = Skips && !bAsks && Skips->GetDefaultAsString().ToBool();
	TArray<FString> All, Hidden;
	bool bInOrder = true; // Each one more than the one before, so that it's a number made one
	const UEnum* const Enum = Node->Enum;
	int64 From = 0;
	for (int32 i = 0; i < Enum->NumEnums() - 1; i++)
	{
		const FString Entry = FPurrGraphWriter::Entry(Type, Enum->GetNameStringByIndex(i));
		if (Enum->HasMetaData(TEXT("Hidden"), i) || Enum->HasMetaData(TEXT("Spacer"), i))
		{
			Hidden.Add(One + TEXT(" == ") + Entry);
			if (bSkips) continue;
		}
		From = All.IsEmpty() ? Enum->GetValueByIndex(i) : From;
		bInOrder = bInOrder && Enum->GetValueByIndex(i) == From + All.Num();
		All.Add(Entry);
	}
	FString Item = From ? FString::Printf(TEXT("%s(%s + %lld)"), *Type, *Count, From) : Type + TEXT("(") + Count + TEXT(")");
	if (!bInOrder)
	{
		Item = All.Last();
		for (int32 i = All.Num() - 1; i-- > 0;) Item = FString::Printf(TEXT("%s == %d ? %s : %s"), *Count, i, *All[i], *Item);
	}
	const UEdGraphPin* Body = Node->FindPin(UK2Node_ForEachElementInEnum::InsideLoopPinName);
	const bool bAfter = ReadAfter(Body, { Is });
	KeepRound(Is, One, bAfter);
	FString First = FString::Printf(TEXT("%s%s = %s;"), bAfter ? TEXT("") : *FString::Printf(TEXT("const %s "), *Type), *One, *Item);
	if (bAsks && Hidden.Num())
	{
		const int32 Ahead = Lines.Num();
		First += FString::Printf(TEXT(" if ((%s) && (%s)) continue;"), *In(Skips), *FString::Join(Hidden, TEXT(" || ")));
		if (Lines.Num() != Ahead)
		{
			Fail(Node, EachTime);
		}
	}
	Methods[Current].Own.Add(Count);
	Put(Node, FString::Printf(TEXT("for (int32 %s = 0; %s < %d; %s++)"), *Count, *Count, All.Num(), *Count));
	RunBody(Node, Body, First);
	if (bAfter && bSkips && Enum->NumEnums() > 1) // The last one it came to, though it skipped it
	{
		Put(Node, One + TEXT(" = ") + FPurrGraphWriter::Entry(Type, Enum->GetNameStringByIndex(Enum->NumEnums() - 2)) + TEXT(";"));
	}
	return Follow(Node->FindPin(S::PN_Then));
}

// Length, Contains and the others that change nothing have no Exec pins here, though a graph can show them. Not each one that
// does is in the match: Random Array Item isn't
static bool OnlyReads(const UK2Node_CallFunction* Node)
{
	return Purr::LibraryForm(Node->GetTargetFunction()->GetFName()) != nullptr;
}
static const TCHAR* const HidePins = TEXT("It only reads, and a simulated graph has it with no Exec pins. Right-click it and choose Hide Exec pins.");

// The nodes that run. Those that only say something are forms (PurrGraphForms.cpp)
void FPurrGraphWriter::RunArray(const UK2Node_CallFunction* Node)
{
	const FName Name = Node->FunctionReference.GetMemberName();
	const UEdGraphPin* Gives = Given(Node);
	const FString To = Gives && Gives->LinkedTo.Num() ? Keep(Gives) + TEXT(" = ") : FString();
	const FString Array = In(Node, TEXT("TargetArray"));
	if (Name == TEXT("Array_Add"))
	{
		Put(Node, FString::Printf(TEXT("%s%s.Add(%s);"), *To, *Array, *In(Node, TEXT("NewItem"))));
	}
	else if (Name == TEXT("Array_AddUnique"))
	{
		const FString Does = FString::Printf(TEXT("%s.AddUnique(%s);"), *Array, *In(Node, TEXT("NewItem")));
		if (To.IsEmpty())
		{
			Put(Node, Does);
			return;
		}
		// The node gives -1 for what was there, where TArray gives its index
		const FString Had = FString::Printf(TEXT("Had%d"), ++Made), At = FString::Printf(TEXT("At%d"), Made);
		Put(Node, FString::Printf(TEXT("const int32 %s = %s.Num();"), *Had, *Array));
		Put(Node, FString::Printf(TEXT("const int32 %s = %s"), *At, *Does));
		Put(Node, FString::Printf(TEXT("%s%s.Num() > %s ? %s : INDEX_NONE;"), *To, *Array, *Had, *At));
	}
	else if (Name == TEXT("Array_Insert"))
	{
		Put(Node, FString::Printf(TEXT("%s.Insert(%s, %s);"), *Array, *In(Node, TEXT("NewItem")), *In(Node, TEXT("Index"))));
	}
	else if (Name == TEXT("Array_Append"))
	{
		Put(Node, FString::Printf(TEXT("%s.Append(%s);"), *Array, *In(Node, TEXT("SourceArray"))));
	}
	else if (Name == TEXT("Array_Remove"))
	{
		Put(Node, FString::Printf(TEXT("%s.RemoveAt(%s);"), *Array, *In(Node, TEXT("IndexToRemove"))));
	}
	else if (Name == TEXT("Array_RemoveItem"))
	{
		Put(Node, FString::Printf(TEXT("%s%s.Remove(%s)%s;"), *To, *Array, *In(Node, TEXT("Item")), To.IsEmpty() ? TEXT("") : TEXT(" > 0")));
	}
	else if (Name == TEXT("Array_Clear"))
	{
		Put(Node, Array + TEXT(".Empty();"));
	}
	else if (Name == TEXT("Array_Resize"))
	{
		Put(Node, FString::Printf(TEXT("%s.SetNum(%s);"), *Array, *In(Node, TEXT("Size"))));
	}
	else if (Name == TEXT("Array_Swap"))
	{
		Put(Node, FString::Printf(TEXT("%s.Swap(%s, %s);"), *Array, *In(Node, TEXT("FirstIndex")), *In(Node, TEXT("SecondIndex"))));
	}
	else if (Name == TEXT("Array_Reverse") || Name == TEXT("Array_Shuffle"))
	{
		const bool bReverse = Name == TEXT("Array_Reverse");
		const FString One = FString::Printf(TEXT("Index%d"), ++Made);
		Put(Node, FString::Printf(TEXT("for (int32 %s = 0; %s < %s.Num()%s; %s++)"), *One, *One, *Array, bReverse ? TEXT(" / 2") : TEXT(""), *One));
		Put(Node, TEXT("{"));
		Depth++;
		const FString With = bReverse ? Array + TEXT(".Num() - 1 - ") + One : TEXT("Match::RandRange(") + One + TEXT(", ") + Array + TEXT(".Num() - 1)");
		Put(Node, FString::Printf(TEXT("%s.Swap(%s, %s);"), *Array, *One, *With));
		Depth--;
		Put(Node, TEXT("}"));
	}
	else if (Name == TEXT("Array_Set"))
	{
		const UEdGraphPin* Fits = Node->FindPinChecked(TEXT("bSizeToFit"));
		FString Index = In(Node, TEXT("Index"));
		if (Past(Fits) || Fits->GetDefaultAsString() == TEXT("true"))
		{
			const FString At = FString::Printf(TEXT("At%d"), ++Made);
			Put(Node, FString::Printf(TEXT("const int32 %s = %s;"), *At, *Index));
			Put(Node, FString::Printf(TEXT("if (%s%s.Num() <= %s) %s.SetNum(%s + 1);"), Past(Fits) ? *(In(Fits) + TEXT(" && ")) : TEXT(""), *Array, *At, *Array, *At));
			Index = At;
		}
		Put(Node, FString::Printf(TEXT("%s[%s] = %s;"), *Array, *Index, *In(Node, TEXT("Item"))));
	}
	else if (Name.ToString().StartsWith(TEXT("Sort"))) // Sort String Array and the ones for numbers
	{
		const UEdGraphPin* Order = Node->FindPin(TEXT("SortOrder"));
		const UEdGraphPin* Sorted = Node->FindPinChecked(TEXT("TargetArray"));
		FEdGraphPinType Of = Sorted->PinType;
		Of.ContainerType = EPinContainerType::None;
		const FString One = TypeName(Of);
		if (Order && Past(Order))
		{
			Fail(Node, TEXT("Choose Sort Order on the node, with no wire to it: the match's build reads it."));
			return;
		}
		const UEdGraphPin* Stable = Node->FindPin(TEXT("bStableSort"));
		const FString Does = Array + (Stable && (Past(Stable) || Stable->DefaultValue.ToBool()) ? TEXT(".StableSort(") : TEXT(".Sort("));
		const bool bNames = Of.PinCategory == S::PC_Name, bDown = Order && Order->DefaultValue == TEXT("Descending");
		const FString Takes = bNames || Of.PinCategory == S::PC_String ? TEXT("const ") + One + TEXT("&") : TEXT("const ") + One;
		// Names go by their letters, Lexical Sort or not: Unreal's other order is another on each machine
		const TCHAR* const Less = bNames ? bDown ? TEXT("B.LexicalLess(A)") : TEXT("A.LexicalLess(B)") : TEXT("B < A");
		Put(Node, Does + (bNames || bDown ? FString::Printf(TEXT("[](%s A, %s B) { return %s; }"), *Takes, *Takes, Less) : FString()) + TEXT(");"));
	}
	else if (Name == TEXT("FilterArray"))
	{
		const UEdGraphPin* Class = Node->FindPinChecked(TEXT("FilterClass"));
		const UClass* Is = Past(Class) ? nullptr : Cast<UClass>(Class->DefaultObject);
		if (!Purr::IsSimulated(Is))
		{
			Fail(Node, TEXT("Choose a simulated Actor's class in Filter Class, with no wire to it: the match's build reads it."));
			return;
		}
		const FString Found = Keep(Node->FindPinChecked(TEXT("FilteredArray"))), One = FString::Printf(TEXT("Item%d"), ++Made), It = FString::Printf(TEXT("Is%d"), Made);
		Put(Node, Found + TEXT(".Empty();"));
		Put(Node, FString::Printf(TEXT("for (AActor* %s : %s)"), *One, *Array));
		Put(Node, TEXT("{"));
		Depth++;
		Put(Node, FString::Printf(TEXT("if (%s* %s = Cast<%s>(%s)) %s.Add(%s);"), *NameOf(Is), *It, *NameOf(Is), *One, *Found, *It));
		Depth--;
		Put(Node, TEXT("}"));
	}
	else
	{
		Fail(Node, OnlyReads(Node) ? HidePins : Purr::RollsArray(Name) ? Purr::RollsArray(Name) : TEXT("A simulated graph can't do this to an array yet. It has Add, Add Unique, Insert, Append Array, Remove Index, Remove Item, Clear, Resize, Swap, Reverse, Shuffle, Sort, Filter Array, Set Array Elem, Length, Contains, Find Item, Get, Is Valid Index, Is Empty and Last Index."));
	}
}

// Max of Int Array, Min of Float Array and the others, which run by themselves for what reads one of the two they give
FString FPurrGraphWriter::MostOf(const UK2Node_CallFunction* Node, const UEdGraphPin* Pin)
{
	const UFunction* Function = Node->GetTargetFunction();
	const FString Name = Function ? Function->GetName() : FString();
	if (!Function || Function->GetOwnerClass() != UKismetMathLibrary::StaticClass() || !Name.EndsWith(TEXT("Array")) || !(Name.StartsWith(TEXT("MaxOf")) || Name.StartsWith(TEXT("MinOf"))))
	{
		return FString();
	}
	const UEdGraphPin* Array = Node->Pins.FindByPredicate([](const UEdGraphPin* One) { return One->Direction == EGPD_Input && One->PinType.IsArray(); })[0];
	const FString Of = Looped(Array), One = FString::Printf(TEXT("Index%d"), ++Made), At = FString::Printf(TEXT("At%d"), Made);
	Put(Node, FString::Printf(TEXT("int32 %s = %s.Num() - 1;"), *At, *Of)); // What it gives for one with nothing in it is -1
	Put(Node, FString::Printf(TEXT("for (int32 %s = %s; %s >= 0; %s--)"), *One, *At, *One, *One)); // Back, so that the first of equals is it
	Put(Node, TEXT("{"));
	Depth++;
	Put(Node, FString::Printf(TEXT("if (%s[%s] %s %s[%s]) %s = %s;"), *Of, *One, Name.StartsWith(TEXT("Max")) ? TEXT(">=") : TEXT("<="), *Of, *At, *At, *One));
	Depth--;
	Put(Node, TEXT("}"));
	return Pin->PinName.ToString().StartsWith(TEXT("IndexOf")) ? At : FString::Printf(TEXT("(%s < 0 ? 0 : %s[%s])"), *At, *Of, *At);
}

void FPurrGraphWriter::RunMapOrSet(const UK2Node_CallFunction* Node)
{
	const FName Name = Node->FunctionReference.GetMemberName();
	const UEdGraphPin* Gives = Given(Node);
	const bool bWanted = Gives && Gives->LinkedTo.Num();
	auto Each = [&](FName Pin, TFunctionRef<FString(const FString&)> Does)
	{
		const FString One = FString::Printf(TEXT("Item%d"), ++Made);
		const FString Of = Looped(Node->FindPinChecked(Pin));
		Put(Node, FString::Printf(TEXT("for (const auto& %s : %s)"), *One, *Of));
		Put(Node, TEXT("{"));
		Depth++;
		Put(Node, Does(One));
		Depth--;
		Put(Node, TEXT("}"));
	};
	if (Name == TEXT("Map_Add"))
	{
		Put(Node, FString::Printf(TEXT("%s.Add(%s, %s);"), *In(Node, TEXT("TargetMap")), *In(Node, TEXT("Key")), *In(Node, TEXT("Value"))));
	}
	else if (Name == TEXT("Set_Add"))
	{
		Put(Node, FString::Printf(TEXT("%s.Add(%s);"), *In(Node, TEXT("TargetSet")), *In(Node, TEXT("NewItem"))));
	}
	else if (Name == TEXT("Map_Remove") || Name == TEXT("Set_Remove"))
	{
		const bool bMap = Name == TEXT("Map_Remove");
		const FString Does = FString::Printf(TEXT("%s.Remove(%s)"), *In(Node, bMap ? TEXT("TargetMap") : TEXT("TargetSet")), *In(Node, bMap ? TEXT("Key") : TEXT("Item")));
		Put(Node, bWanted ? Keep(Gives) + TEXT(" = ") + Does + TEXT(" > 0;") : Does + TEXT(";"));
	}
	else if (Name == TEXT("Map_Clear") || Name == TEXT("Set_Clear"))
	{
		Put(Node, In(Node, Name == TEXT("Map_Clear") ? TEXT("TargetMap") : TEXT("TargetSet")) + TEXT(".Empty();"));
	}
	else if (Name == TEXT("Map_Keys") || Name == TEXT("Map_Values"))
	{
		const bool bKeys = Name == TEXT("Map_Keys");
		const FString Of = In(Node, TEXT("TargetMap"));
		Put(Node, Of + (bKeys ? TEXT(".GenerateKeyArray(") : TEXT(".GenerateValueArray(")) + Keep(Node->FindPinChecked(bKeys ? TEXT("Keys") : TEXT("Values"))) + TEXT(");"));
	}
	else if (Name == TEXT("Set_AddItems") || Name == TEXT("Set_RemoveItems"))
	{
		const bool bAdd = Name == TEXT("Set_AddItems");
		const FString Of = In(Node, TEXT("TargetSet"));
		Each(bAdd ? TEXT("NewItems") : TEXT("Items"), [&](const FString& One) { return Of + (bAdd ? TEXT(".Add(") : TEXT(".Remove(")) + One + TEXT(");"); });
	}
	else if (Name == TEXT("Set_ToArray") || Name == TEXT("Set_Union") || Name == TEXT("Set_Intersection") || Name == TEXT("Set_Difference"))
	{
		const FString B = Name == TEXT("Set_ToArray") ? FString() : In(Node, TEXT("B"));
		const FString To = Keep(Node->FindPinChecked(TEXT("Result")));
		const FString If = Name == TEXT("Set_Intersection") ? TEXT("if (") : Name == TEXT("Set_Difference") ? TEXT("if (!") : TEXT("");
		auto Put1 = [&](const FString& One) { return (If.IsEmpty() ? If : If + B + TEXT(".Contains(") + One + TEXT(")) ")) + To + TEXT(".Add(") + One + TEXT(");"); };
		Put(Node, To + TEXT(".Empty();"));
		Each(TEXT("A"), Put1);
		if (Name == TEXT("Set_Union"))
		{
			Each(TEXT("B"), Put1);
		}
	}
	else
	{
		Fail(Node, OnlyReads(Node) ? HidePins : TEXT("A simulated graph can't do this to a map or a set yet. Maps have Add, Remove, Clear, Find, Contains, Keys, Values, Length and Is Empty; sets have Add, Remove, Clear, Contains Item, To Array, Length, Is Empty, Union, Intersection and Difference; both have For Each Loop."));
	}
}
