// Interfaces in a simulated graph, made as a Blueprint Interface or in the project's C++: written as C++ has them, and a call
// of one as its Execute_

#include "PurrGraphWriter.h"

#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_Message.h"
#include "K2Node_Self.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "PurrBuild.h"
#include "PurrNames.h"
#include "SourceCodeNavigation.h"
#include "UObject/Interface.h"

using S = UEdGraphSchema_K2;

namespace
{
	TSet<const UClass*> Drawn;           // Blueprint Interfaces that this build's graphs name
	TMap<const UClass*, bool> Projects;  // Whether C++'s is the project's

	bool IsGiven(const FProperty& One) // By what's called, and no pin that hands one in
	{
		return One.HasAnyPropertyFlags(CPF_OutParm) && !One.HasAnyPropertyFlags(CPF_ReferenceParm);
	}
}

const UClass* FPurrGraphWriter::FaceOf(const UFunction* Function)
{
	const UClass* Of = Function ? Function->GetOwnerClass()->GetAuthoritativeClass() : nullptr;
	if (!Of || (Of->HasAnyClassFlags(CLASS_Interface) && Of != UInterface::StaticClass()))
	{
		return Of;
	}
	const UFunction* Its = Of->ClassGeneratedBy ? FPurrBlueprints::FaceEvent(Of, Function->GetFName()) : nullptr; // A Blueprint's own of it
	return Its ? Its->GetOwnerClass()->GetAuthoritativeClass() : nullptr;
}

bool FPurrGraphWriter::IsFace(const UClass* Class)
{
	if (!Class || !Class->HasAnyClassFlags(CLASS_Interface) || Class == UInterface::StaticClass())
	{
		return false;
	}
	if (Class->ClassGeneratedBy)
	{
		return true;
	}
	if (const bool* Known = Projects.Find(Class))
	{
		return *Known;
	}
	FString Header;
	return Projects.Add(Class, FSourceCodeNavigation::FindClassHeaderPath(Class, Header) && FPaths::IsUnderDirectory(Header, FPurrBuild::SourceFolder()));
}

FString FPurrGraphWriter::NameOfFace(const UClass* Face, const TCHAR* First)
{
	Face = const_cast<UClass*>(Face)->GetAuthoritativeClass();
	if (Face->ClassGeneratedBy)
	{
		Drawn.Add(Face);
	}
	return Purr::FaceName(*Face, First);
}

// A Blueprint's one output is what its function returns, and with more each is a reference it sets. C++'s own says which
bool FPurrGraphWriter::Signature(const UFunction* Of, FString& Gives, TArray<FString>& Takes, FString* Why, FString* Empty)
{
	Gives = TEXT("void");
	int32 Outs = 0;
	for (TFieldIterator<FProperty> It(Of); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		Outs += IsGiven(**It);
	}
	for (TFieldIterator<FProperty> It(Of); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		FEdGraphPinType Is;
		GetDefault<S>()->ConvertPropertyToPinType(*It, Is);
		const FString Type = TypeName(Is), Name = Purr::CodeName(It->GetName());
		if (Type.IsEmpty())
		{
			if (Why)
			{
				*Why = FString::Printf(TEXT("The match can't take its '%s', %s."), *It->GetDisplayNameText().ToString(), *S::TypeToText(Is).ToString());
			}
			return false;
		}
		if (It->HasAnyPropertyFlags(CPF_ReturnParm) || (IsGiven(**It) && Outs == 1 && !Of->HasAnyFunctionFlags(FUNC_Native)))
		{
			Gives = Type;
			if (Empty)
			{
				*Empty = Nothing(Is);
			}
		}
		else if (IsGiven(**It) || ByReference(Of, It->GetFName()))
		{
			Takes.Add(Type + TEXT("& ") + Name);
		}
		else
		{
			const bool bWhole = Is.IsContainer() || Type == TEXT("FString");
			Takes.Add((bWhole ? TEXT("const ") + Type + TEXT("&") : Type) + TEXT(" ") + Name);
		}
	}
	return true;
}

void FPurrGraphWriter::ForgetFaces()
{
	Drawn.Reset();
	Projects.Reset();
}

// Those made in the editor, each by its name, with the methods the match can take. What they name may name others
void FPurrGraphWriter::DrawnFaces(TMap<FString, FString>& All)
{
	for (const UClass* Face : TSet<const UClass*>(Drawn))
	{
		const FString Name = Purr::CodeName(*Face), Its = NameOfFace(Face);
		if (All.Contains(Name))
		{
			continue;
		}
		FString Out = FString::Printf(TEXT("// %s\nUINTERFACE() class %s : public UInterface\n{\n\tGENERATED_BODY()\n};\nclass %s\n{\n\tGENERATED_BODY()\npublic:\n"), *Face->ClassGeneratedBy->GetPathName(), *NameOfFace(Face, TEXT("U")), *Its);
		TArray<const UFunction*> Has;
		for (TFieldIterator<UFunction> It(Face, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			Has.Add(*It);
		}
		Has.Sort([](const UFunction& A, const UFunction& B) { return A.GetName() < B.GetName(); });
		for (const UFunction* One : Has)
		{
			FString Gives;
			TArray<FString> Takes;
			if (One->HasAnyFunctionFlags(FUNC_BlueprintEvent) && Signature(One, Gives, Takes))
			{
				Out += FString::Printf(TEXT("\tUFUNCTION(BlueprintNativeEvent) %s %s(%s)%s;\n"), *Gives, *Purr::CodeName(One->GetName()), *FString::Join(Takes, TEXT(", ")), One->HasAnyFunctionFlags(FUNC_Const) ? TEXT(" const") : TEXT(""));
			}
		}
		All.Add(Name, Out + TEXT("};\n"));
	}
}

// What a call hands a function: what it takes, and a local for each output but the one it returns
TArray<FString> FPurrGraphWriter::Handed(const UK2Node_CallFunction* Node, const UFunction* Function)
{
	TArray<FString> All;
	for (TFieldIterator<FProperty> It(Function); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
	{
		const UEdGraphPin* Pin = Node->FindPin(It->GetFName());
		if (!It->HasAnyPropertyFlags(CPF_ReturnParm) && Pin && Pin != Given(Node))
		{
			All.Add(Pin->Direction == EGPD_Output ? Keep(Pin) : ByReference(Function, It->GetFName()) ? Place(Pin) : In(Pin));
		}
	}
	return All;
}

// Through a variable of the interface, on a class that has it, or a Message to anything at all
FString FPurrGraphWriter::FaceCall(const UK2Node_CallFunction* Node, const UClass* Face)
{
	const UFunction* Its = Face->FindFunctionByName(Node->FunctionReference.GetMemberName());
	FString Gives, Why;
	TArray<FString> Takes;
	if (!Its || !IsFace(Face))
	{
		return Fail(Node, FString::Printf(TEXT("%s is no interface of this project's, so nothing in the match answers to it. Use a Blueprint Interface, or one declared in the project's C++."), *Face->GetName()));
	}
	if (!Signature(Its, Gives, Takes, &Why))
	{
		return Fail(Node, Why);
	}
	const UEdGraphPin* Self = Node->FindPin(S::PN_Self, EGPD_Input), *From = Self ? Past(Self) : nullptr;
	const bool bFace = From && Self->PinType.PinCategory == S::PC_Interface;
	const FString Whom = !From || Cast<UK2Node_Self>(From->GetOwningNode()) ? FString(Me) : In(Self), Method = Purr::CodeName(Its->GetName());
	const bool bEvent = Its->HasAnyFunctionFlags(FUNC_BlueprintEvent);
	const bool bMessage = Node->IsA<UK2Node_Message>();
	const FString Args = FString::Join(Handed(Node, Its), TEXT(", ")), Name = NameOfFace(Face);
	if (bEvent)
	{
		Owner.NeedFace(Face, Its->GetFName());
	}
	const FString Object = bFace ? Wrapped(Whom) + TEXT(".GetObject()") : Whom;
	const FString Does = bEvent ? Name + TEXT("::Execute_") + Method + TEXT("(") + Object + (Args.IsEmpty() ? TEXT("") : TEXT(", ")) + Args + TEXT(")")
		: (bMessage && !bFace ? TEXT("Cast<") + Name + TEXT(">(") + Whom + TEXT(")") : Wrapped(Whom)) + TEXT("->") + Method + TEXT("(") + Args + TEXT(")");
	if (!bMessage)
	{
		return Does;
	}
	// To what hasn't it a Message does nothing, and its outputs are then what each type starts with
	TArray<const UEdGraphPin*> Outs;
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		if (Pin->Direction == EGPD_Output && !IsExec(Pin) && !Pin->ParentPin && (Pin != Given(Node) || Pin->LinkedTo.Num() || Pin->SubPins.Num()))
		{
			Outs.Add(Pin);
		}
	}
	const FString Whole = (Given(Node) && Outs.Contains(Given(Node)) ? Keep(Given(Node)) + TEXT(" = ") : FString()) + Does + TEXT(";");
	if (bEvent && (Outs.IsEmpty() || (Outs.Num() == 1 && Outs[0] == Given(Node))))
	{
		Put(Node, Whole); // Execute_ does the same
		return FString();
	}
	Put(Node, FString::Printf(TEXT("if (UKismetSystemLibrary::DoesImplementInterface(%s, %s::StaticClass()))"), *Object, *NameOfFace(Face, TEXT("U"))));
	Put(Node, TEXT("{"));
	Put(Node, TEXT("	") + Whole);
	Put(Node, TEXT("}"));
	if (Outs.Num())
	{
		Put(Node, TEXT("else"));
		Put(Node, TEXT("{"));
		for (const UEdGraphPin* Pin : Outs)
		{
			Put(Node, TEXT("	") + Keep(Pin) + TEXT(" = ") + Nothing(Pin->PinType) + TEXT(";"));
		}
		Put(Node, TEXT("}"));
	}
	return FString();
}
