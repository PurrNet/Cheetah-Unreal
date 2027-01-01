#include "PurrNames.h"

#include "Engine/DataTable.h"
#include "Hash/CityHash.h"
#include "StructUtils/UserDefinedStruct.h"

// Two may share a name, so which one it is follows it: the same on every machine, and in the editor and Play
static FString WithPath(const UObject& Of, const FString& Name)
{
	const FTCHARToUTF8 Path(*Of.GetPathName());
	return FString::Printf(TEXT("%s_%08x"), *Purr::CodeName(Name), uint32(CityHash64(Path.Get(), uint32(Path.Length()))));
}

FString Purr::CodeName(const FString& Name)
{
	FString Out;
	for (const TCHAR Letter : Name)
	{
		const bool bPlain = Letter < 128 && (FChar::IsAlnum(Letter) || Letter == '_');
		Out += bPlain ? FString::Chr(Letter) : FString::Printf(TEXT("_%02x"), uint32(Letter));
	}
	return Out.IsEmpty() || FChar::IsDigit(Out[0]) ? TEXT("_") + Out : Out;
}

FString Purr::CodeName(const UClass& Class)
{
	if (Class.HasAnyClassFlags(CLASS_Native))
	{
		return FString(Class.GetPrefixCPP()) + Class.GetName();
	}
	FString Name = Class.GetName();
	Name.RemoveFromEnd(TEXT("_C"));
	return WithPath(Class, Name);
}

FString Purr::AreaName(const UClass& Area)
{
	return (Area.HasAnyClassFlags(CLASS_Native) ? TEXT("") : TEXT("UNavArea_")) + CodeName(Area);
}

FString Purr::FaceName(const UClass& Interface, const TCHAR* First)
{
	return First + (Interface.HasAnyClassFlags(CLASS_Native) ? CodeName(Interface).Mid(1) : CodeName(Interface));
}

FString Purr::CodeName(const UScriptStruct& Struct)
{
	return Struct.IsNative() ? Struct.GetStructCPPName() : WithPath(Struct, TEXT("F") + Struct.GetName());
}

FString Purr::CodeName(const UEnum& Enum)
{
	return Enum.IsNative() ? Enum.CppType : WithPath(Enum, TEXT("E") + Enum.GetName());
}

// Unreal keeps a member made in the editor as MaxHealth_5_0123456789ABCDEF0123456789ABCDEF, whose number no other of its
// struct's has
static FString NamedInEditor(const FString& Name, bool bNumbered)
{
	constexpr int32 Id = 1 + 32;
	int32 At;
	const FString Left = Name.LeftChop(Id);
	return Name.Len() <= Id || Name[Name.Len() - Id] != '_' || !Left.FindLastChar(TEXT('_'), At) || At == 0 ? Name : bNumbered ? Left : Left.Left(At);
}

FString Purr::CodeName(const FProperty& Property)
{
	const UUserDefinedStruct* In = Cast<UUserDefinedStruct>(Property.GetOwnerStruct());
	if (!In)
	{
		return CodeName(Property.GetName());
	}
	const FString Name = NamedInEditor(Property.GetName(), false);
	for (TFieldIterator<FProperty> It(In); It; ++It) // Two that only their spaces tell apart
	{
		if (*It != &Property && NamedInEditor(It->GetName(), false) == Name)
		{
			return CodeName(NamedInEditor(Property.GetName(), true));
		}
	}
	return CodeName(Name);
}

bool Purr::IsLoose(const UStruct& Struct)
{
	return Struct.IsChildOf(FTableRowBase::StaticStruct()) || Struct.IsA<UUserDefinedStruct>();
}

// By a struct's name, and which members of each struct that asked are of them
static TMultiMap<FString, FString> LeftOf;
static TMap<const UStruct*, TSet<FName>> LeftIn;

void Purr::LearnLeft(TConstArrayView<FString> Lines)
{
	LeftOf.Reset();
	LeftIn.Reset();
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("left\t")) && Line.ParseIntoArray(Words, TEXT("\t")) == 3)
		{
			LeftOf.Add(Words[1], Words[2]);
		}
	}
}

bool Purr::IsLeft(const UStruct& Of, const FProperty& Member)
{
	const UScriptStruct* Struct = Cast<UScriptStruct>(&Of);
	if (!Struct || LeftOf.IsEmpty() || !IsLoose(Of))
	{
		return false;
	}
	const TSet<FName>* Its = LeftIn.Find(Struct);
	if (!Its)
	{
		TSet<FName> Found;
		TArray<FString> Names;
		LeftOf.MultiFind(CodeName(*Struct), Names);
		for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			if (Names.Contains(CodeName(**It))) Found.Add(It->GetFName());
		}
		Its = &LeftIn.Add(Struct, MoveTemp(Found));
	}
	return Its->Contains(Member.GetFName());
}

FString Purr::NameText(FName Name, bool bKey)
{
	FString Out = Name.IsNone() ? FString() : Name.ToString();
	for (int32 i = 0; bKey && i < Out.Len(); i++)
	{
		Out[i] = Out[i] >= 'A' && Out[i] <= 'Z' ? TCHAR(Out[i] + 32) : Out[i]; // As Purr's ToLower does
	}
	return Out;
}

FString Purr::NameText(const FNameProperty& Type, const void* Value)
{
	const FMapProperty* Map = Type.GetOwner<FMapProperty>();
	return NameText(Type.GetPropertyValue(Value), (Map && Map->KeyProp == &Type) || Type.GetOwner<FSetProperty>());
}

FName Purr::NameOf(FStringView Text)
{
	return Text.IsEmpty() ? NAME_None : FName(Text.Left(NAME_SIZE - 1));
}

const UScriptStruct* Purr::FieldOfPlace(FName Field)
{
	return Field == PlaceFields[0] ? TBaseStructure<FVector>::Get() : Field == PlaceFields[1] ? TBaseStructure<FRotator>::Get() : Field == PlaceFields[2] ? TBaseStructure<FTransform>::Get() : nullptr;
}
