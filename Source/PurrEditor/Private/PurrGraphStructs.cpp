// Structs in a simulated graph, and those and the enums made in the editor, written as the C++ they'd be
// (notes/unreal/editor-types.md)

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/DataTable.h"
#include "InputCoreTypes.h"
#include "K2Node_MatchResult.h"
#include "K2Node_StructOperation.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/StringOutputDevice.h"
#include "PurrCurves.h"
#include "PurrGraphForms.h"
#include "PurrNames.h"
#include "Simulated.h"
#include "UObject/StructOnScope.h"

using S = UEdGraphSchema_K2;

namespace
{
	// Those made in the editor that this build's graphs name
	TSet<const UField*> InEditor;
	// ...and the functions that give an enum's names as text, by what each is called
	TMap<FString, FString> Names;
	// Of those, the ones sent or heard, and the player's input: the one there is, whoever made it
	TSet<const UScriptStruct*> Sent;
	const UScriptStruct* Steers = nullptr;
	// ...and the match's result, one too
	const UScriptStruct* Ends = nullptr;

	FEdGraphPinType PinType(const FProperty& Property)
	{
		FEdGraphPinType Is;
		GetDefault<S>()->ConvertPropertyToPinType(&Property, Is);
		return Is;
	}

	// Whether a pin says one as numbers and not by its members' names
	bool IsWord(const UScriptStruct* Struct)
	{
		return Purr::IsMath(Struct) || Struct == TBaseStructure<FTransform>::Get() || Struct == FKey::StaticStruct();
	}
}

FString FPurrGraphWriter::NameOf(const UScriptStruct& Struct)
{
	if (!Struct.IsNative())
	{
		InEditor.Add(&Struct);
	}
	return Purr::CodeName(Struct);
}

FString FPurrGraphWriter::NameOf(const UEnum& Enum)
{
	if (!Enum.IsNative())
	{
		InEditor.Add(&Enum);
	}
	return Purr::CodeName(Enum);
}

void FPurrGraphWriter::ForgetTypes()
{
	InEditor.Reset();
	Names.Reset();
	Sent.Reset();
	Steers = Ends = nullptr;
	ForgetFaces();
}

// The first member the match has no such thing for, or, in an input, that has no fixed size: `Icon`, or `Item's Icon`
static FString CantSay(const UScriptStruct& Struct, bool bInput, FString& Type)
{
	for (TFieldIterator<FProperty> It(&Struct); It; ++It)
	{
		const FString Name = Struct.GetAuthoredNameForField(*It);
		const FEdGraphPinType Is = PinType(**It);
		if (FPurrGraphWriter::FieldType(Is).IsEmpty() || (bInput && (Is.IsContainer() || Is.PinCategory == S::PC_String || Is.PinCategory == S::PC_Name)))
		{
			Type = S::TypeToText(Is).ToString();
			return Name;
		}
		const FProperty* Of = *It;
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Of)) Of = Array->Inner;
		else if (const FSetProperty* Set = CastField<FSetProperty>(Of)) Of = Set->ElementProp;
		else if (const FMapProperty* Map = CastField<FMapProperty>(Of)) Of = Map->ValueProp;
		const FStructProperty* In = CastField<FStructProperty>(Of);
		if (const FString Its = In && Purr::IsLoose(*In->Struct) ? CantSay(*In->Struct, bInput, Type) : FString(); !Its.IsEmpty())
		{
			return Name + TEXT("'s ") + Its;
		}
	}
	return FString();
}

void FPurrGraphWriter::Says(const UEdGraphNode* Node, const UScriptStruct* Struct, bool bInput)
{
	if (!Struct)
	{
		return;
	}
	const FString Name = Struct->GetName();
	if (bInput && Steers && Steers != Struct)
	{
		Fail(Node, FString::Printf(TEXT("A game has one input, and another graph takes %s. Put the members of %s in it, and take that here."), *Steers->GetName(), *Name));
		return;
	}
	Steers = bInput ? Struct : Steers;
	if (Struct->IsNative())
	{
		return; // C++ says what it derives from
	}
	FString Type;
	const FString Member = CantSay(*Struct, bInput, Type);
	if (!Member.IsEmpty() && bInput)
	{
		Fail(Node, FString::Printf(TEXT("%s can't be the player's input with its %s, %s: every tick's is sent. It holds numbers, booleans, enums, vectors, rotators, players, simulated Actors, and structures of those. Send the rest with a Match Command when it changes."), *Name, *Member, *Type));
	}
	else if (!Member.IsEmpty())
	{
		Fail(Node, FString::Printf(TEXT("%s can't be an event with its %s, %s, which the match has none of. Take it out of the structure, or make one for the event without it, and read it from the asset or the table on the machine that hears the event."), *Name, *Member, *Type));
	}
	if (!bInput)
	{
		Sent.Add(Struct);
	}
	if (Steers && Sent.Contains(Steers))
	{
		Fail(Node, FString::Printf(TEXT("%s is the player's input, which the match only reads, and an event too. Make a structure for each."), *Name));
	}
	if (Struct == Ends)
	{
		Fail(Node, FString::Printf(TEXT("%s is the match's result too. Make a structure for each."), *Name));
	}
}

// The first member that means nothing once the match is over: an Actor, or what only this build of the game can name
static FString GoesWithMatch(const UScriptStruct& Struct, bool& bActor)
{
	const auto Points = [&bActor](const FProperty* Is)
	{
		const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(Is);
		const FStructProperty* In = CastField<FStructProperty>(Is);
		bActor = Is && (Is->IsA<FInterfaceProperty>() || (Object && !Is->IsA<FClassProperty>() && Object->PropertyClass->IsChildOf(AActor::StaticClass())));
		return bActor || Object || (In && FPurrCurve::IsOne(In->Struct));
	};
	for (TFieldIterator<FProperty> It(&Struct); It; ++It)
	{
		const FProperty* Of = *It;
		const FProperty* Key = nullptr;
		if (const FArrayProperty* Array = CastField<FArrayProperty>(Of)) Of = Array->Inner;
		else if (const FSetProperty* Set = CastField<FSetProperty>(Of)) Of = Set->ElementProp;
		else if (const FMapProperty* Map = CastField<FMapProperty>(Of))
		{
			Of = Map->ValueProp;
			Key = Map->KeyProp;
		}
		const FString Name = Struct.GetAuthoredNameForField(*It);
		if ((Key && Points(Key)) || Points(Of))
		{
			return Name;
		}
		const FStructProperty* In = CastField<FStructProperty>(Of);
		if (const FString Its = In && Purr::IsLoose(*In->Struct) ? GoesWithMatch(*In->Struct, bActor) : FString(); !Its.IsEmpty())
		{
			return Name + TEXT("'s ") + Its;
		}
	}
	return FString();
}

FString FPurrGraphWriter::Result(const UK2Node_MatchResult* Node)
{
	const UScriptStruct* Struct = Node->Struct;
	if (!Struct)
	{
		return Fail(Node, TEXT("It has lost its result: the C++ USTRUCT was renamed or removed, or the structure's asset deleted. Delete the node, and add the one that has the result's name."));
	}
	const FString Name = Struct->GetName();
	if (Ends && Ends != Struct)
	{
		return Fail(Node, FString::Printf(TEXT("A match has one result, and another graph has %s. Put the members of %s in it, and use that here."), *Ends->GetName(), *Name));
	}
	if (!Struct->IsNative()) // Else C++ says what it derives from, and holds
	{
		FString Type;
		bool bActor = false;
		if (Struct == Steers || Sent.Contains(Struct))
		{
			return Fail(Node, FString::Printf(TEXT("%s is %s too. Make a structure for each."), *Name, Struct == Steers ? TEXT("the player's input") : TEXT("an event")));
		}
		if (const FString Member = GoesWithMatch(*Struct, bActor); !Member.IsEmpty())
		{
			return Fail(Node, bActor ? FString::Printf(TEXT("%s can't be the match's result with its %s, an Actor, which is gone when the match is over. Keep its player, a Player ID, or a number or its name."), *Name, *Member)
				: FString::Printf(TEXT("%s can't be the match's result with its %s, which only this build of the game can name. Keep its name, a String."), *Name, *Member));
		}
		if (const FString Member = CantSay(*Struct, false, Type); !Member.IsEmpty())
		{
			return Fail(Node, FString::Printf(TEXT("%s can't be the match's result with its %s, %s, which the match has none of. It holds players, numbers, booleans, text, enums, vectors, and structures, arrays, sets and maps of those."), *Name, *Member, *Type));
		}
	}
	Ends = Struct;
	return TEXT("Match::Result<") + NameOf(*Struct) + TEXT(">()");
}

// Enum to String and Enum to Name: the names Unreal's own nodes give in the editor
FString FPurrGraphWriter::Named(const UEnum& Enum, const FString& Is, bool bName)
{
	const FString Type = NameOf(Enum), Called = Type.Replace(TEXT("::"), TEXT("_")) + (bName ? TEXT("_Name") : TEXT("_Text"));
	if (!Names.Contains(Called))
	{
		FString Out = FString::Printf(TEXT("%s %s(%s Is)\n{\n\tswitch (Is)\n\t{\n"), bName ? TEXT("FName") : TEXT("FString"), *Called, *Type);
		TSet<int64> Said; // Two entries may be one number, which has the first's name
		for (int32 i = 0; i < (Enum.ContainsExistingMax() ? Enum.NumEnums() - 1 : Enum.NumEnums()); i++)
		{
			const FString Text = bName ? Enum.GetNameByIndex(i).ToString() : Enum.GetDisplayNameTextByIndex(i).ToString();
			if (!Said.Contains(Enum.GetValueByIndex(i))) Out += FString::Printf(TEXT("\tcase %s: return %s;\n"), *Entry(Type, Enum.GetNameStringByIndex(i)), *Purr::Quoted(Text));
			Said.Add(Enum.GetValueByIndex(i));
		}
		Names.Add(Called, Out + (bName ? TEXT("\t}\n\treturn NAME_None;\n}\n") : TEXT("\t}\n\treturn FString();\n}\n")));
	}
	return Called + TEXT("(") + Is + TEXT(")");
}

FString FPurrGraphWriter::EditorTypes()
{
	TMap<FString, FString> All = Names;
	TSet<const UField*> Done;
	for (int32 Had = -1; Had != All.Num();) // One's functions may take another
	{
		Had = All.Num();
		DrawnFaces(All);
	}
	for (TSet<const UField*> Left = InEditor; Left.Num(); Left = InEditor.Difference(Done)) // What a struct has may name others
	{
		for (const UField* One : Left)
		{
			Done.Add(One);
			const UEnum* Enum = Cast<UEnum>(One);
			FString Out = FString::Printf(TEXT("// %s\n"), *One->GetPathName());
			if (Enum)
			{
				FString Has;
				for (int32 i = 0; i < (Enum->ContainsExistingMax() ? Enum->NumEnums() - 1 : Enum->NumEnums()); i++)
				{
					Has += FString::Printf(TEXT("%s%s = %lld"), i ? TEXT(", ") : TEXT(""), *Enum->GetNameStringByIndex(i), Enum->GetValueByIndex(i));
				}
				All.Add(Purr::CodeName(*Enum), Out + FString::Printf(TEXT("UENUM() enum class %s : uint8 { %s };\n"), *Purr::CodeName(*Enum), *Has));
				continue;
			}
			const UScriptStruct* Struct = CastChecked<UScriptStruct>(One);
			const FString Name = Purr::CodeName(*Struct);
			Out += FString::Printf(TEXT("USTRUCT() struct %s : public %s\n{\n\tGENERATED_BODY()\n"), *Name, Struct == Steers ? TEXT("FMatchInput") : Struct == Ends ? TEXT("FMatchResult")
				: Sent.Contains(Struct) ? TEXT("FTableRowBase, public FMatchEvent") : TEXT("FTableRowBase"));
			const FStructOnScope Its(Struct);
			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				const FString Member = Purr::CodeName(**It), Type = FieldType(PinType(**It));
				FString Starts;
				if (!Type.IsEmpty())
				{
					Starts = Value(nullptr, **It, It->ContainerPtrToValuePtr<void>(Its.GetStructMemory()), FString::Printf(TEXT("%s's %s"), *Struct->GetName(), *Member));
				}
				const bool bNone = Starts.IsEmpty() || Starts.EndsWith(TEXT("()"));
				Out += FString::Printf(TEXT("\tUPROPERTY() %s %s%s;\n"), Type.IsEmpty() ? TEXT("FUnrealOnly") : *Type, *Member, bNone ? TEXT("") : *(TEXT(" = ") + Starts));
			}
			All.Add(Name, Out + TEXT("};\n"));
			DrawnFaces(All);
		}
	}
	All.KeySort(TLess<FString>());
	FString Whole;
	for (const TPair<FString, FString>& One : All)
	{
		Whole += One.Value;
	}
	return All.Num() ? TEXT("// Generated from the structs, enums and interfaces made in the editor by the Cheetah plugin. Do not edit: edit those.\n") + Whole : Whole;
}

// A struct's member as the match has it, by the name its pin has
FString FPurrGraphWriter::Member(const UEdGraphNode* Node, const UScriptStruct* Struct, const FString& Name)
{
	const FProperty* Its = Struct ? Struct->FindPropertyByName(FName(Name)) : nullptr;
	if (!Its)
	{
		return Name;
	}
	if (Purr::IsLoose(*Struct) && FieldType(PinType(*Its)).IsEmpty())
	{
		return Fail(Node, FString::Printf(TEXT("'%s' of %s is of a type only Unreal has, so the match has none of it. Leave its pin alone here, and read it from the asset or the table in Event Tick or an event of this machine's."),
			*Struct->GetAuthoredNameForField(Its), *Struct->GetName()));
	}
	return Purr::CodeName(*Its);
}

// What a Make node makes, or a split pin's parts do. Before: what each part's pin has before its member's name
FString FPurrGraphWriter::Make(const UEdGraphNode* Node, const UScriptStruct& Struct, TConstArrayView<UEdGraphPin*> Pins, const FString& Before)
{
	TArray<FString> Items;
	for (const UEdGraphPin* Pin : Pins)
	{
		if (Pin->Direction != EGPD_Input || IsExec(Pin) || (Before.IsEmpty() && Pin->ParentPin))
		{
			continue;
		}
		const bool bNoAsset = Pin->IsDefaultAsStringEmpty() && Pin->AutogeneratedDefaultValue == TEXT("None"); // As Unreal says one starts with no asset
		const bool bAsIs = !Past(Pin) && Pin->SubPins.IsEmpty() && (bNoAsset || Pin->DoesDefaultValueMatchAutogenerated());
		if (bAsIs && Purr::IsLoose(Struct))
		{
			continue; // As the struct has it, or none of the match's
		}
		Items.Add(TEXT(".") + Member(Node, &Struct, Pin->PinName.ToString().RightChop(Before.Len())) + TEXT(" = ") + In(Pin));
	}
	return NameOf(Struct) + TEXT("{") + FString::Join(Items, TEXT(", ")) + TEXT("}");
}

// What is at At as C++ says it. Called: for who reads that it can't
FString FPurrGraphWriter::Value(const UEdGraphNode* Node, const FProperty& Property, const void* At, const FString& Called)
{
	const FEdGraphPinType Is = PinType(Property);
	TArray<FString> Items;
	if (const FArrayProperty* Array = CastField<FArrayProperty>(&Property))
	{
		FScriptArrayHelper All(Array, At);
		for (int32 i = 0; i < All.Num(); i++)
		{
			Items.Add(Value(Node, *Array->Inner, All.GetRawPtr(i), Called));
		}
	}
	else if (const FSetProperty* Set = CastField<FSetProperty>(&Property))
	{
		FScriptSetHelper All(Set, At);
		for (FScriptSetHelper::FIterator One(All); One; ++One)
		{
			Items.Add(Value(Node, *Set->ElementProp, All.GetElementPtr(One), Called));
		}
	}
	else if (const FMapProperty* Map = CastField<FMapProperty>(&Property))
	{
		FScriptMapHelper All(Map, At);
		for (FScriptMapHelper::FIterator One(All); One; ++One)
		{
			Items.Add(TEXT("{") + Value(Node, *Map->KeyProp, All.GetKeyPtr(One), Called) + TEXT(", ") + Value(Node, *Map->ValueProp, All.GetValuePtr(One), Called) + TEXT("}"));
		}
	}
	if (Is.IsContainer())
	{
		return TypeName(Is) + (Items.Num() ? TEXT("{") + FString::Join(Items, TEXT(", ")) + TEXT("}") : FString(TEXT("()")));
	}
	if (const FStructProperty* Struct = CastField<FStructProperty>(&Property); Struct && !IsWord(Struct->Struct))
	{
		return Filled(Node, *Struct->Struct, At, Called);
	}
	else if (Struct && FPurrCurve::IsOne(Struct->Struct))
	{
		return Struct->Struct->CompareScriptStruct(At, FStructOnScope(Struct->Struct).GetStructMemory(), 0) ? NameOf(*Struct->Struct) + TEXT("()")
			: Fail(Node, FString::Printf(TEXT("%s starts with a curve drawn in it, which the match has of Actors and data assets alone. Make it a Curve asset, and a variable of that type."), *Called));
	}
	if (const FObjectPropertyBase* Object = CastField<FObjectPropertyBase>(&Property))
	{
		return Literal(Node, Is, FString(), Object->GetObjectPropertyValue(At), Called);
	}
	FString Said;
	FBlueprintEditorUtils::PropertyValueToString_Direct(&Property, static_cast<const uint8*>(At), Said, nullptr);
	return Literal(Node, Is, Said, nullptr, Called);
}

// A struct with what is at At, each member that isn't as one starts
FString FPurrGraphWriter::Filled(const UEdGraphNode* Node, const UScriptStruct& Struct, const void* At, const FString& Called)
{
	const FStructOnScope Starts(&Struct);
	TArray<FString> Items;
	for (TFieldIterator<FProperty> It(&Struct); It; ++It)
	{
		if (!It->Identical_InContainer(At, Starts.GetStructMemory()) && !(Purr::IsLoose(Struct) && FieldType(PinType(**It)).IsEmpty()))
		{
			Items.Add(TEXT(".") + Purr::CodeName(**It) + TEXT(" = ") + Value(Node, **It, It->ContainerPtrToValuePtr<void>(At), Called));
		}
	}
	return NameOf(Struct) + (Items.Num() ? TEXT("{") + FString::Join(Items, TEXT(", ")) + TEXT("}") : FString(TEXT("()")));
}

// One as Unreal exports it, (Damage=5,Name="Sword"). Empty where it can't be read
FString FPurrGraphWriter::Imported(const UEdGraphNode* Node, const UScriptStruct& Struct, const FString& Said, const FString& Called)
{
	FStructOnScope Its(&Struct);
	FStringOutputDevice Wrong;
	if (!Struct.ImportText(*Said, Its.GetStructMemory(), nullptr, PPF_SerializedAsImportText, &Wrong, Struct.GetName()) || !Wrong.IsEmpty())
	{
		return FString();
	}
	if (!IsWord(&Struct))
	{
		return Filled(Node, Struct, Its.GetStructMemory(), Called);
	}
	// As a pin says one
	FEdGraphPinType Is;
	Is.PinCategory = S::PC_Struct;
	Is.PinSubCategoryObject = const_cast<UScriptStruct*>(&Struct);
	auto Three = [](double X, double Y, double Z) { return FString::Printf(TEXT("%f,%f,%f"), X, Y, Z); };
	if (&Struct == TBaseStructure<FVector>::Get())
	{
		const FVector& At = *reinterpret_cast<const FVector*>(Its.GetStructMemory());
		return Literal(Node, Is, Three(At.X, At.Y, At.Z), nullptr, Called);
	}
	if (&Struct == TBaseStructure<FRotator>::Get())
	{
		const FRotator& Turn = *reinterpret_cast<const FRotator*>(Its.GetStructMemory());
		return Literal(Node, Is, Three(Turn.Pitch, Turn.Yaw, Turn.Roll), nullptr, Called);
	}
	return &Struct == TBaseStructure<FTransform>::Get() ? Literal(Node, Is, reinterpret_cast<const FTransform*>(Its.GetStructMemory())->ToString(), nullptr, Called) : FString();
}
