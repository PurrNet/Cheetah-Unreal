#include "PurrNames.h"

#include "Hash/CityHash.h"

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
	// The same on every machine, and in the editor and Play
	const FTCHARToUTF8 Path(*Class.GetPathName());
	return FString::Printf(TEXT("%s_%08x"), *CodeName(Name), uint32(CityHash64(Path.Get(), uint32(Path.Length()))));
}

FString Purr::CodeName(const FProperty& Property)
{
	return CodeName(Property.GetName());
}
