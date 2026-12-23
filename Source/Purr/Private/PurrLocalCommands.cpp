#include "PurrMatch.h"

#if !UE_BUILD_SHIPPING
#include "Components/ActorComponent.h"
#include "GameFramework/Actor.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PurrModule.h"
#include "PurrNames.h"
#include "UObject/StructOnScope.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "purr_unreal.h"

namespace
{
	const UEnum* LocalEnum(const FProperty* Field)
	{
		if (const auto* Enum = CastField<FEnumProperty>(Field)) return Enum->GetEnum();
		if (const auto* Byte = CastField<FByteProperty>(Field)) return Byte->Enum;
		return nullptr;
	}

	FString KindOfLocal(const FProperty* Field)
	{
		if (Field->ArrayDim != 1 || (Field->HasAnyPropertyFlags(CPF_OutParm) && !Field->HasAnyPropertyFlags(CPF_ConstParm))) return {};
		if (const UEnum* Enum = LocalEnum(Field))
		{
			TArray<FString> Members;
			for (int32 I = 0; I < Enum->NumEnums(); ++I)
			{
				const FString Member = Enum->GetNameStringByIndex(I);
				if (!Member.EndsWith(TEXT("_MAX"))) Members.Add(Member);
			}
			return Enum->GetName() + TEXT("=") + FString::Join(Members, TEXT(","));
		}
		if (CastField<FBoolProperty>(Field)) return TEXT("bool");
		if (CastField<FStrProperty>(Field) || CastField<FNameProperty>(Field)) return TEXT("string");
		if (CastField<FByteProperty>(Field)) return TEXT("byte");
		if (CastField<FIntProperty>(Field)) return TEXT("int");
		if (CastField<FInt64Property>(Field)) return TEXT("long");
		if (CastField<FFloatProperty>(Field)) return TEXT("float");
		if (CastField<FDoubleProperty>(Field)) return TEXT("double");
		if (const auto* Struct = CastField<FStructProperty>(Field))
		{
			if (Struct->Struct == TBaseStructure<FVector2D>::Get()) return TEXT("float2");
			if (Struct->Struct == TBaseStructure<FVector>::Get() || Struct->Struct == TBaseStructure<FRotator>::Get()) return TEXT("float3");
			if (Struct->Struct == TBaseStructure<FQuat>::Get() || Struct->Struct->GetFName() == NAME_Vector4) return TEXT("float4");
			if (Struct->Struct == TBaseStructure<FIntPoint>::Get()) return TEXT("int2");
			if (Struct->Struct == TBaseStructure<FIntVector>::Get()) return TEXT("int3");
		}
		return {};
	}

	bool SetLocalValue(const FProperty* Field, void* Memory, const FString& Word)
	{
		void* To = Field->ContainerPtrToValuePtr<void>(Memory);
		if (const auto* Text = CastField<FStrProperty>(Field)) Text->SetPropertyValue(To, Word);
		else if (const auto* Name = CastField<FNameProperty>(Field)) Name->SetPropertyValue(To, Purr::NameOf(Word));
		else if (const auto* Flag = CastField<FBoolProperty>(Field)) Flag->SetPropertyValue(To, Word == TEXT("true"));
		else if (const auto* Struct = CastField<FStructProperty>(Field))
		{
			TArray<FString> Parts;
			Word.ParseIntoArray(Parts, TEXT(","), false);
			auto V = [&Parts](int32 I) { return FCString::Atod(*Parts[I]); };
			if (Parts.Num() == 2 && Struct->Struct == TBaseStructure<FVector2D>::Get()) *static_cast<FVector2D*>(To) = FVector2D(V(0), V(1));
			else if (Parts.Num() == 3 && Struct->Struct == TBaseStructure<FVector>::Get()) *static_cast<FVector*>(To) = FVector(V(0), V(1), V(2));
			else if (Parts.Num() == 3 && Struct->Struct == TBaseStructure<FRotator>::Get()) *static_cast<FRotator*>(To) = FRotator(V(0), V(1), V(2));
			else if (Parts.Num() == 4 && Struct->Struct == TBaseStructure<FQuat>::Get()) *static_cast<FQuat*>(To) = FQuat(V(0), V(1), V(2), V(3));
			else if (Parts.Num() == 4 && Struct->Struct->GetFName() == NAME_Vector4) *static_cast<FVector4*>(To) = FVector4(V(0), V(1), V(2), V(3));
			else if (Parts.Num() == 2 && Struct->Struct == TBaseStructure<FIntPoint>::Get()) *static_cast<FIntPoint*>(To) = FIntPoint(int32(V(0)), int32(V(1)));
			else if (Parts.Num() == 3 && Struct->Struct == TBaseStructure<FIntVector>::Get()) *static_cast<FIntVector*>(To) = FIntVector(int32(V(0)), int32(V(1)), int32(V(2)));
			else return false;
		}
		else
		{
			const auto* EnumField = CastField<FEnumProperty>(Field);
			const FNumericProperty* Number = EnumField ? EnumField->GetUnderlyingProperty() : CastField<FNumericProperty>(Field);
			if (!Number) return false;
			if (const UEnum* Enum = LocalEnum(Field)) Number->SetIntPropertyValue(To, Enum->GetValueByNameString(Word));
			else if (Number->IsFloatingPoint()) Number->SetFloatingPointPropertyValue(To, FCString::Atod(*Word));
			else Number->SetIntPropertyValue(To, FCString::Atoi64(*Word));
		}
		return true;
	}
}

// Only register the project's explicitly marked functions. Never resolve a function from console input.
void UPurrMatch::RegisterLocalCommands()
{
	FString Why;
	const purr_unreal_api* Api = FPurrModule::Native(Why);
	if (!Api || !Api->console || !Api->console(Match, "", 12)) return;
	TArray<FString> Lines;
	FFileHelper::LoadFileToStringArray(Lines, *(ConsoleFolder / TEXT("game.fields")));
	TMap<FString, TSet<FString>> Methods;
	for (const FString& Line : Lines)
	{
		TArray<FString> Words;
		if (Line.StartsWith(TEXT("local\t")) && Line.ParseIntoArray(Words, TEXT("\t")) == 3)
			Methods.FindOrAdd(Words[1]).Add(Words[2]);
	}
	if (!Methods.Num()) return;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		if (It->HasAnyClassFlags(CLASS_NewerVersionExists)) continue;
		const FString Owner = Purr::CodeName(**It);
		const TSet<FString>* Allowed = Methods.Find(Owner);
		if (!Allowed) continue;
		for (TFieldIterator<UFunction> Fn(*It, EFieldIteratorFlags::ExcludeSuper); Fn; ++Fn)
		{
			const FString Method = Purr::CodeName(Fn->GetName());
			if (!Allowed->Contains(Method) || Fn->HasAnyFunctionFlags(FUNC_Net | FUNC_Delegate) || Fn->GetReturnProperty()) continue;
			const FString Key = Owner + TEXT(".") + Method;
			FString Signature = Key;
			for (TFieldIterator<FProperty> Field(*Fn); Field && Field->HasAnyPropertyFlags(CPF_Parm); ++Field)
				Signature += TEXT(" ") + KindOfLocal(*Field) + TEXT(" ") + Purr::CodeName(**Field);
			const char* Error = Api->console(Match, TCHAR_TO_UTF8(*Signature), 11);
			if (Error && !*Error) LocalCommands.Add(Key, *Fn);
			else if (Error) UE_LOG(LogPurr, Error, TEXT("%s  %s"), *Key, UTF8_TO_TCHAR(Error));
		}
	}
}

FString UPurrMatch::InvokeLocal(const FString& Request, bool& bSuccess)
{
	bSuccess = false;
	TArray<FString> Words;
	Request.ParseIntoArray(Words, TEXT("\n"), false);
	UFunction* Function = Words.Num() ? LocalCommands.FindRef(Words[0]).Get() : nullptr;
	if (!Function) return TEXT("Local command unavailable. Rebuild the game.");
	UClass* Owner = Function->GetOwnerClass();
	UObject* Receiver = nullptr;
	if (Function->HasAnyFunctionFlags(FUNC_Static)) Receiver = Owner->GetDefaultObject();
	else
	{
		for (TObjectIterator<UObject> It; It; ++It)
		{
			if (!It->IsA(Owner) || It->IsTemplate() || !IsValid(*It) || It->GetWorld() != GetWorld()) continue;
			if (const UActorComponent* Part = Cast<UActorComponent>(*It); Part && !Part->IsRegistered()) continue;
			if (Receiver) return TEXT("Several live receivers for ") + Words[0] + TEXT(". Use a static command or keep one instance.");
			Receiver = *It;
		}
	}
	if (!Receiver) return TEXT("No live receiver for ") + Words[0];
	FStructOnScope Params(Function);
	int32 Index = 1;
	for (TFieldIterator<FProperty> Field(Function); Field && Field->HasAnyPropertyFlags(CPF_Parm); ++Field)
	{
		if (!Words.IsValidIndex(Index) || !SetLocalValue(*Field, Params.GetStructMemory(), Words[Index++]))
			return TEXT("Local parameter changed. Rebuild the game.");
	}
	if (Index != Words.Num()) return TEXT("Local signature changed. Rebuild the game.");
	Receiver->ProcessEvent(Function, Params.GetStructMemory());
	bSuccess = true;
	return TEXT("Ran ") + Words[0];
}
#endif
